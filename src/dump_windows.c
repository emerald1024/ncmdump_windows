#include "dump.h"
#include <limits.h>

static uint8_t core_key[0x10] = {
	0x68, 0x7A, 0x48, 0x52,
       	0x41, 0x6D, 0x73, 0x6F,
       	0x35, 0x6B, 0x49, 0x6E,
       	0x62, 0x61, 0x78, 0x57
}; 

static uint8_t meta_key[0x10] = {
	0x23, 0x31, 0x34, 0x6C, 
	0x6A, 0x6B, 0x5F, 0x21,
	0x5C, 0x5D, 0x26, 0x30,
	0x55, 0x3C, 0x27, 0x28
};

static uint8_t header_valid[] = {
       	0x43, 0x54, 0x45, 0x4e,
       	0x46, 0x44, 0x41, 0x4d
};

// UTF-8 字符串转宽字符（用于 Windows 文件名）
#ifdef _WIN32
wchar_t *utf8_to_wide(const char *utf8_str)
{
	if (!utf8_str) return NULL;
	
	// 计算需要的缓冲区大小
	int needed = MultiByteToWideChar(CP_UTF8, 0, utf8_str, -1, NULL, 0);
	if (needed == 0) return NULL;
	
	wchar_t *wide_str = (wchar_t *)malloc(needed * sizeof(wchar_t));
	if (!wide_str) return NULL;
	
	// 进行实际转换
	if (MultiByteToWideChar(CP_UTF8, 0, utf8_str, -1, wide_str, needed) == 0) {
		free(wide_str);
		return NULL;
	}
	
	return wide_str;
}
#endif

static uint8_t *pkcs7_unpad(uint8_t *data, uint32_t *len_addr)
{
	uint32_t len = *len_addr;
	if (!len || data[len - 1] < 1 || data[len - 1] > 16 ||
	    data[len - 1] > len)
		return NULL;
	uint8_t padding = data[len - 1];
	for (uint32_t i = len - padding; i < len; i++)
		if (data[i] != padding)
			return NULL;
	*len_addr = len - padding;
	data[*len_addr] = '\0';
	return data;
}

static uint32_t read_le32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
	       (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

uint8_t *dump(uint8_t *filedata, size_t filesize,
		uint32_t *music_file_size, char **filename)
{
	size_t offset = 10;
	if (filesize < offset + 4 ||
	    memcmp(filedata, header_valid, sizeof(header_valid)) != 0)
		return NULL;

	uint32_t key_length = read_le32(filedata + offset);
	offset += 4;
	if (key_length < 32 || key_length % 16 || key_length > filesize - offset)
		return NULL;
	const uint8_t *key_data = filedata + offset;
	offset += key_length;

	if (filesize - offset < 4)
		return NULL;
	uint32_t meta_length = read_le32(filedata + offset);
	offset += 4;
	if (meta_length <= 22 || meta_length > INT_MAX || meta_length > filesize - offset)
		return NULL;
	const uint8_t *meta_data = filedata + offset + 22;
	offset += meta_length;

	if (filesize - offset < 13)
		return NULL;
	uint32_t image_size = read_le32(filedata + offset + 9);
	offset += 13;
	if (image_size >= filesize - offset)
		return NULL;
	offset += image_size;
	size_t music_size = filesize - offset;
	if (music_size > UINT32_MAX)
		return NULL;

	uint8_t *key = malloc(key_length);
	if (!key)
		return NULL;
	for (uint32_t i = 0; i < key_length; i++)
		key[i] = key_data[i] ^ 0x64;
	struct AES_ctx ctx;
	AES_init_ctx(&ctx, core_key);
	for (uint32_t i = 0; i < key_length; i += 16)
		AES_ECB_decrypt(&ctx, key + i);
	if (!pkcs7_unpad(key, &key_length) || key_length <= 17) {
		free(key);
		return NULL;
	}

	uint8_t key_box[256];
	for (size_t i = 0; i < sizeof(key_box); i++)
		key_box[i] = i;
	uint32_t last_byte = 0, key_offset = 17;
	for (size_t i = 0; i < sizeof(key_box); i++) {
		uint8_t swap = key_box[i];
		uint32_t c = (swap + last_byte + key[key_offset++]) & 0xff;
		if (key_offset == key_length)
			key_offset = 17;
		key_box[i] = key_box[c];
		key_box[c] = swap;
		last_byte = c;
	}
	free(key);

	meta_length -= 22;
	char *base64 = malloc(meta_length);
	if (!base64)
		return NULL;
	for (uint32_t i = 0; i < meta_length; i++)
		base64[i] = meta_data[i] ^ 0x63;
	size_t decoded_size;
	uint8_t *meta = b64_decode_ex(base64, meta_length, &decoded_size);
	free(base64);
	if (!meta)
		return NULL;
	if (decoded_size == 0 || decoded_size % 16) {
		free(meta);
		return NULL;
	}

	AES_init_ctx(&ctx, meta_key);
	for (size_t i = 0; i < decoded_size; i += 16)
		AES_ECB_decrypt(&ctx, meta + i);
	uint32_t plain_size = (uint32_t)decoded_size;
	if (!pkcs7_unpad(meta, &plain_size) || plain_size <= 6) {
		free(meta);
		return NULL;
	}
	cJSON *json = cJSON_Parse((const char *)meta + 6);
	free(meta);
	const cJSON *name = cJSON_GetObjectItem(json, "musicName");
	const cJSON *format = cJSON_GetObjectItem(json, "format");
	if (!cJSON_IsString(name) || !cJSON_IsString(format)) {
		cJSON_Delete(json);
		return NULL;
	}

	size_t filename_size = strlen(name->valuestring) + strlen(format->valuestring) + 2;
	char *output_name = malloc(filename_size);
	uint8_t *music_data = malloc(music_size);
	if (!output_name || !music_data) {
		free(output_name);
		free(music_data);
		cJSON_Delete(json);
		return NULL;
	}
	snprintf(output_name, filename_size, "%s.%s", name->valuestring, format->valuestring);
	cJSON_Delete(json);

	for (size_t i = 0; i < music_size; i++) {
		uint8_t tmp = (i + 1) & 0xff;
		music_data[i] = filedata[offset + i] ^
			key_box[(key_box[tmp] + key_box[(key_box[tmp] + tmp) & 0xff]) & 0xff];
	}
	*filename = output_name;
	*music_file_size = (uint32_t)music_size;
	return music_data;
}

#ifndef _WIN32
int work_convert_posix(char *input_path, int delete_source)
{
	int fd = open(input_path, O_RDONLY);
	if (fd == -1) {
		perror(input_path);
		return -1;
	}

	struct stat st;
	if (fstat(fd, &st) == -1 || !S_ISREG(st.st_mode) ||
	    st.st_size <= 0 || (uintmax_t)st.st_size > SIZE_MAX) {
		close(fd);
		return -1;
	}
	size_t filesize = (size_t)st.st_size;
	void *filedata = mmap(NULL, filesize, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (filedata == MAP_FAILED) {
		perror(input_path);
		return -1;
	}

	uint32_t music_size;
	char *filename;
	uint8_t *music = dump(filedata, filesize, &music_size, &filename);
	munmap(filedata, filesize);
	if (!music)
		return -1;

	for (char *p = filename; *p; p++)
		if (*p == '/')
			*p = '_';

	int status = -1;
	FILE *out = fopen(filename, "wbx");
	if (!out) {
		perror(filename);
	} else {
		int success = fwrite(music, 1, music_size, out) == music_size &&
			      fflush(out) == 0 &&
			      (!delete_source || fsync(fileno(out)) == 0);
		if (fclose(out) != 0)
			success = 0;
		if (!success) {
			fprintf(stderr, "Failed to write %s\n", filename);
			unlink(filename);
		} else if (delete_source && unlink(input_path) != 0) {
			perror(input_path);
		} else {
			status = 0;
		}
	}
	free(music);
	free(filename);
	return status;
}

#else

int work_convert_windows(char *input_path, int delete_source)
{
	HANDLE file = CreateFileA(input_path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		ps("Failed to open input file\n");
	}

	LARGE_INTEGER filesize;
	if (!GetFileSizeEx(file, &filesize)) {
		ps("Failed to get file size.\n");
		return -1;
	}

	HANDLE fileMapping = CreateFileMapping(file, NULL, PAGE_READWRITE, 0,0, NULL);
	void *filedata = MapViewOfFile(fileMapping, FILE_MAP_READ, 0, 0, 0);
	if (filedata == NULL) {
		ps("Failed to map view of file.\n");
		CloseHandle(fileMapping);
		CloseHandle(file);
		return -1;
	}

	CloseHandle(fileMapping);

	uint32_t music_file_size = 0;
	char *filename = NULL;
	uint8_t *decode_file_data = dump(filedata, filesize.QuadPart, &music_file_size, &filename);
	if (!decode_file_data) {
		ps("decode_file_data ERROR!");
		UnmapViewOfFile(filedata);
		CloseHandle(file);
		return -1;
	}

	// 生成转换文件
	wchar_t *wide_filename = utf8_to_wide(filename);
	if (!wide_filename) {
		ps("Failed to convert filename to wide character!");
		UnmapViewOfFile(filedata);
		CloseHandle(file);
		free(decode_file_data);
		free(filename);
		return -1;
	}

    HANDLE outFile = CreateFileW(
        wide_filename, 
        GENERIC_WRITE, 
        0, 
        NULL, 
        CREATE_ALWAYS, 
        FILE_ATTRIBUTE_NORMAL, 
        NULL
    );
    if (outFile == INVALID_HANDLE_VALUE) {
        ps("outfd ERROR!");
        free(wide_filename);
        UnmapViewOfFile(filedata);
        CloseHandle(file);
        free(decode_file_data);
        free(filename);
        return -1;
    }

    // 写入输出文件
    DWORD written = 0;
    uint32_t tmp_offset = 0;
    while (tmp_offset < music_file_size) {
        uint32_t to_write = music_file_size - tmp_offset;
        if (!WriteFile(outFile, decode_file_data + tmp_offset, to_write, &written, NULL)) {
            ps("WriteFile ERROR!");
            free(wide_filename);
            CloseHandle(outFile);
            UnmapViewOfFile(filedata);
            CloseHandle(file);
            free(decode_file_data);
            free(filename);
            return -1;
        }
        tmp_offset += written;
    }

    // 关闭文件句柄和解除映射
    CloseHandle(outFile);
    UnmapViewOfFile(filedata);
    CloseHandle(file);

    // 如果指定了 -x 选项，删除原 ncm 文件
    if (delete_source) {
        if (remove(input_path) != 0) {
            ps("Failed to delete source file\n");
        }
    }

    // 释放内存
    free(wide_filename);
    free(decode_file_data);
    free(filename);
	return 0;
}

// 新增函数：支持指定输出目录的转换
int work_convert_windows_with_output(char *input_path, char *output_path, int delete_source)
{
	HANDLE file = CreateFileA(input_path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return -1;
	}

	LARGE_INTEGER filesize;
	if (!GetFileSizeEx(file, &filesize)) {
		CloseHandle(file);
		return -1;
	}

	HANDLE fileMapping = CreateFileMapping(file, NULL, PAGE_READONLY, 0, 0, NULL);
	void *filedata = MapViewOfFile(fileMapping, FILE_MAP_READ, 0, 0, 0);
	if (filedata == NULL) {
		CloseHandle(fileMapping);
		CloseHandle(file);
		return -1;
	}

	CloseHandle(fileMapping);

	uint32_t music_file_size = 0;
	char *filename = NULL;
	uint8_t *decode_file_data = dump(filedata, filesize.QuadPart, &music_file_size, &filename);
	if (!decode_file_data) {
		UnmapViewOfFile(filedata);
		CloseHandle(file);
		return -1;
	}

	// 转换输出路径为宽字符
	wchar_t *wide_output_path = utf8_to_wide(output_path);
	if (!wide_output_path) {
		UnmapViewOfFile(filedata);
		CloseHandle(file);
		free(decode_file_data);
		free(filename);
		return -1;
	}

    HANDLE outFile = CreateFileW(
        wide_output_path, 
        GENERIC_WRITE, 
        0, 
        NULL, 
        CREATE_ALWAYS, 
        FILE_ATTRIBUTE_NORMAL, 
        NULL
    );
    if (outFile == INVALID_HANDLE_VALUE) {
        free(wide_output_path);
        UnmapViewOfFile(filedata);
        CloseHandle(file);
        free(decode_file_data);
        free(filename);
        return -1;
    }

    // 写入输出文件
    DWORD written = 0;
    uint32_t tmp_offset = 0;
    while (tmp_offset < music_file_size) {
        uint32_t to_write = music_file_size - tmp_offset;
        if (!WriteFile(outFile, decode_file_data + tmp_offset, to_write, &written, NULL)) {
            free(wide_output_path);
            CloseHandle(outFile);
            UnmapViewOfFile(filedata);
            CloseHandle(file);
            free(decode_file_data);
            free(filename);
            return -1;
        }
        tmp_offset += written;
    }

    // 关闭文件句柄和解除映射
    CloseHandle(outFile);
    UnmapViewOfFile(filedata);
    CloseHandle(file);

    // 如果指定了删除源文件
    if (delete_source) {
        remove(input_path);
    }

    // 释放内存
    free(wide_output_path);
    free(decode_file_data);
    free(filename);
	return 0;
}
#endif

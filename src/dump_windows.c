#include "dump.h"
#include <errno.h>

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

uint8_t *pkcs7_unpad(uint8_t *data, uint32_t *len_addr)
{
	// size_t len = strlen(data);
	size_t len = *len_addr;
	if (data[len - 1] < 1 || data[len - 1] > 16)
		return NULL;
	uint8_t padding = data[len - 1];
	uint8_t *new_data = malloc(sizeof(uint8_t) * (len - padding));
	memcpy(new_data, data, len - padding);
	// 更新长度
	*len_addr = len - padding;
	free(data);
	return new_data;
}

uint8_t *cut_neteasemusic(uint8_t *data)
{
	uint8_t *new_data = malloc(sizeof(uint8_t) * (strlen(data) - 17));
	memcpy(new_data, data + 17, strlen(data) - 17);
	free(data);
	return new_data;
}

uint8_t *cut_first(uint8_t *data, uint32_t len, uint32_t cut_num)
{
	uint32_t new_len = len - cut_num;
	uint8_t *new_data = malloc(sizeof(uint8_t) * new_len);
	memcpy(new_data, data + cut_num, new_len);
	free(data);
	return new_data;
}

uint8_t *dump(uint8_t *filedata, size_t filesize,
		uint32_t *music_file_size, char **filename)
{
	size_t file_offset = 0;
	// 0. 校验header
	for (size_t i = 0; i < 8; i++) {
		if (header_valid[i] != filedata[i]) {
			goto header_error;
		}
	}

	file_offset = 10;
	uint32_t key_length = *(uint32_t *)(filedata + file_offset);
	uint32_t original_key_length = key_length;

	file_offset += 4;
	uint8_t *key_data_array = malloc(sizeof(uint8_t) * key_length);
	memcpy(key_data_array, (uint8_t *)(filedata + file_offset), key_length);
	
	// 1. 解密RC4的秘钥
	for (size_t i = 0; i < key_length; i++)
		key_data_array[i] ^= 0x64;

	struct AES_ctx ctx;
	AES_init_ctx(&ctx, core_key);
	for (size_t i = 0; i < ((key_length)>>4); i++)
		AES_ECB_decrypt(&ctx, (16*i)+key_data_array);

	key_data_array = pkcs7_unpad(key_data_array, &key_length); // 更新key_length
	// key_data_array = cut_neteasemusic(key_data_array); // 得到的是RC4的秘钥
	key_data_array = cut_first(key_data_array, key_length, 17);
	key_length -= 17;
	
	// key_length = strlen(key_data_array);

	// 生成RC4-KSA
	uint8_t *key_box = malloc(sizeof(uint8_t) * 256);
	for(size_t i = 0; i < 256; i++)
		key_box[i] = i;
	// parray1(key_box, 256);
	uint32_t c=0, last_byte=0, key_offset=0;
	for(size_t i = 0; i < 256; i++) {
		uint8_t swap = key_box[i];
		c = (swap + last_byte + key_data_array[key_offset]) & 0xff;
		key_offset += 1;
		if (key_offset >= key_length)
			key_offset = 0;
		key_box[i] = key_box[c];
		key_box[c] = swap;
		last_byte = c;
	}

	// 2. 解密meta_data
	// file_offset += 128; // 不一定是固定的128
	file_offset += original_key_length;
	if (file_offset > filesize || filesize - file_offset < 4)
		goto pointer_error;
	uint32_t meta_length = *(uint32_t *)(file_offset + filedata);
	px(meta_length);
	file_offset += 4; // meta_data 起始偏移量=0x92 , 0x340=file_offset+meta_length
	if (meta_length > filesize - file_offset ||
	    filesize - file_offset - meta_length < 13)
		goto pointer_error;

	size_t cover_offset = file_offset + meta_length;
	uint32_t cover_frame_size, image_size;
	memcpy(&cover_frame_size, filedata + cover_offset + 5, sizeof(cover_frame_size));
	memcpy(&image_size, filedata + cover_offset + 9, sizeof(image_size));
	size_t image_offset = cover_offset + 13;
	if (image_size > cover_frame_size || cover_frame_size >= filesize - image_offset)
		goto pointer_error;

	// The frame can reserve space even when there is no embedded image.
	size_t audio_offset = image_offset + cover_frame_size;
	uint8_t *meta_data = malloc(sizeof(uint8_t) * meta_length);
	memcpy(meta_data, file_offset + filedata, meta_length);
	// parray1(meta_data, meta_length); // 截止这里是没有问题的
	
	for (size_t i = 0; i < meta_length; i++)
		meta_data[i] ^= 0x63;
	
	// meta_data += 22; // 这里有问题[FIXED] 下面解决了内存泄露
	meta_data = cut_first(meta_data, meta_length, 22);
	
	size_t meta_decode_data_len;
	uint8_t *meta_decode_data = b64_decode_ex(meta_data, meta_length, &meta_decode_data_len); // base64解码后数据

	meta_decode_data_len = (meta_decode_data_len >> 4) << 4;
	
	// base64解码正确, 进行AES解码
	struct AES_ctx ctx2;
	AES_init_ctx(&ctx2, meta_key);
	for (size_t i = 0; i < (meta_decode_data_len >> 4); i++)
		AES_ECB_decrypt(&ctx2, (16*i)+meta_decode_data);

	meta_decode_data = pkcs7_unpad(meta_decode_data, (uint32_t *)&meta_decode_data_len);

	parray1(meta_decode_data, strlen(meta_decode_data));
	ps(meta_decode_data + 6);

	// 成功解析出json格式的元数据, 下一步解析file data
	uint8_t *meta_data_json = meta_decode_data + 6; 
#if 1 // 通过json(文件元数据)得到 文件名/格式
	cJSON *json = cJSON_Parse(meta_data_json);
	char *music_name = strdup(cJSON_GetObjectItem(json,"musicName")->valuestring);
	char *music_format = strdup(cJSON_GetObjectItem(json,"format")->valuestring);
	char *music_file_name = malloc(strlen(music_name)+strlen(music_format)+2);
	memcpy(music_file_name, music_name, strlen(music_name));
	music_file_name[strlen(music_name)] = '.';
	memcpy(music_file_name + strlen(music_name) + 1, music_format, 
			strlen(music_format));
	music_file_name[strlen(music_name)+1+strlen(music_format)] = '\0';
	*filename = music_file_name; // 返回真实文件名
#endif
#ifdef GET_CRC
	uint32_t crc_value;
	memcpy(&crc_value, filedata + cover_offset, sizeof(crc_value));
#endif
#ifdef GET_IMAGE
	if (image_size != 0) {
		uint8_t *image_data = malloc(image_size);
		if (image_data) {
			memcpy(image_data, filedata + image_offset, image_size);
			free(image_data);
		}
	}
#endif

	// 生成mp3文件
	size_t music_size = filesize - audio_offset; // 音频数据字节大小
	uint8_t *music_data = malloc(sizeof(uint8_t) * music_size); // 音频数据(待解密)
	memcpy(music_data, filedata + audio_offset, music_size);
	px(music_size);

	uint8_t *seg_data = music_data;
	uint32_t seg_offset = 0x0;
	while (1) {
		uint32_t seg_size = 0;
		if ((music_size - seg_offset) == 0x0) {
			break;
		}
		else if ((music_size - seg_offset) < 0x8000) {
			seg_size = music_size - seg_offset;
		} else {
			seg_size = 0x8000;
		}
		for (size_t i = 1; i <= seg_size; i++) {
			uint8_t tmp = i & 0xff;
			seg_data[i - 1] ^= key_box[(key_box[tmp] + key_box[(key_box[tmp]+tmp) & 0xff]) & 0xff];
		}

		seg_data += seg_size;
		seg_offset += seg_size;
	}
	*music_file_size = music_size; // 返回真实音乐文件大小
	
	// 释放内存
	free(key_data_array);
	free(key_box);
	free(meta_data);
	free(music_name);
	free(music_format);
	return music_data;
pointer_error:
	free(key_data_array);
	free(key_box);
	ps("pointer error\n");
	return NULL;
header_error:
	ps("header error\n");
	return NULL;
}

#ifndef _WIN32
int work_convert_posix(char *input_path, int delete_source)
{
	int fd = open(input_path, O_RDONLY);
	if (fd == -1)
		return -1;

	struct stat st;
	if (fstat(fd, &st) == -1 || !S_ISREG(st.st_mode) ||
	    st.st_size < 14 || (uintmax_t)st.st_size > SIZE_MAX) {
		close(fd);
		return -1;
	}

	size_t filesize = st.st_size;
	void *filedata = mmap(NULL, filesize, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (filedata == MAP_FAILED)
		return -1;

	uint32_t music_file_size = 0;
	char *filename = NULL;
	uint8_t *decode_file_data = dump(filedata, filesize,
			&music_file_size, &filename);
	munmap(filedata, filesize);
	if (!decode_file_data)
		return -1;

	int status = -1;
	int outfd = -1;
	if (strchr(filename, '/') != NULL)
		goto done;
	outfd = open(filename, O_CREAT | O_WRONLY | O_NOFOLLOW | O_NONBLOCK, 0644);
	if (outfd == -1)
		goto done;

	// Reject aliases of the source before truncating an existing output.
	struct stat out_st;
	if (fstat(outfd, &out_st) == -1 || !S_ISREG(out_st.st_mode) ||
	    (out_st.st_dev == st.st_dev && out_st.st_ino == st.st_ino) ||
	    ftruncate(outfd, 0) == -1)
		goto done;

	size_t offset = 0;
	while (offset < music_file_size) {
		ssize_t written = write(outfd, decode_file_data + offset,
					music_file_size - offset);
		if (written == -1 && errno == EINTR)
			continue;
		if (written <= 0)
			goto done;
		offset += written;
	}

	status = close(outfd);
	outfd = -1;
	if (status == 0 && delete_source)
		status = unlink(input_path);

done:
	if (outfd != -1)
		close(outfd);
	free(decode_file_data);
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

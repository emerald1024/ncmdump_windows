#include <stdio.h>
#include <pthread.h>
#include "dump.h"
#include "thpool.h"

extern char *optarg;

enum { MAX_THREADS = 1024 };

static int has_ncm_extension(const char *name)
{
	size_t len = strlen(name);
	return len >= 4 && strcmp(name + len - 4, ".ncm") == 0;
}

typedef struct
{
	char **file_name;
	int left;
	int right;
	int delete_source;  // 是否删除原 ncm 文件
	int failed;
} ThreadArgs;

void *thread_function(void *arg)
{
	ThreadArgs *args = (ThreadArgs *)arg;
	char **file_name = args->file_name;
	if (!file_name)
	{
		fprintf(stderr, "thread_function file_name error\n");
		return NULL;
	}

	int left = args->left;
	int right = args->right;


	for (int i = left; i < right; i++)
	{
#ifdef _WIN32
		int ret = work_convert_windows(file_name[i], args->delete_source);
#else
		int ret = work_convert_posix(file_name[i], args->delete_source);
#endif
		if (ret == 0)
			printf("[SUCCESS] %s\n", file_name[i]);
		else {
			fprintf(stderr, "[FAILED] %s\n", file_name[i]);
			args->failed = 1;
		}
	}

	return NULL;
}

int main(int argc, char *argv[])
{
	/* 解析命令行 */
	// opterr = 0;
	int option, is_dir = 0;
	int thread_nums = 1; // 默认单线程
	int delete_source = 0; // 是否删除原 ncm 文件
	int status = 0;
	char *work_dir = NULL;
	while ((option = getopt(argc, argv, "o:hd:j:x")) != -1)
	{
		switch (option)
		{
		case 'h':
			printf("Usage %s [OPTIONS] FILES \n"
				   "Convert CloudMusic ncm files to mp3/flac files\n\n"
				   "Examples:\n"
				   "\tncm2dump test.ncm\n"
				   "\tncm2dump test1.ncm test2.ncm test3.ncm\n"
				   "\tncm2dump -d ./download/\n"
				   "\tncm2dump -j 6 -d ./download/\n"
				   "\tncm2dump -x test.ncm\n\n"
				   "Options:\n"
				   "\t-h                   display HELP and EXIT\n"
				   "\t-j [N]               start N threads to convert\n"
				   "\t-d <Directory>       batch convert ncm in a specified <directory>\n"
				   "\t-x                   delete source ncm file after conversion\n"
				   "",
				   argv[0]);
			goto END;
			break;

		case 'o':
			// printf("arg is %s\n", optarg);
			break;
		case 'd':
			is_dir = 1;
			work_dir = optarg;
			// printf("arg is %s\n", optarg);
			break;
		case 'j': {
			char *end;
			long n = strtol(optarg, &end, 10);
			if (end == optarg || *end || n < 1 || n > MAX_THREADS) {
				fprintf(stderr, "-j expects a thread count from 1 to %d\n", MAX_THREADS);
				return 1;
			}
			thread_nums = (int)n;
			break;
		}
		case 'x':
			delete_source = 1;
			break;
		default: // 选项和参数不规范直接exit
			return 1;
		}
	}

	// 没有输入文件
	if (optind == argc && !is_dir)
	{
		printf("%s: fatal error: no input files. USE %s -h\n",
			   argv[0], argv[0]);
		return 1;
	}

	char **file_queue = &argv[optind];
	size_t file_nums = argc - optind;

	// 创建线程池
	// threadpool pool = thpool_init(thread_nums);

	char **file_name = NULL;
	int count = 0;
	if (!is_dir)
	{
		file_name = malloc(sizeof(char *) * file_nums);
		if (!file_name)
			return 1;
		for (size_t i = 0; i < file_nums; i++)
		{
			// 过滤不合法文件名
			if (has_ncm_extension(file_queue[i]))
				file_name[count++] = file_queue[i];
			else {
				fprintf(stderr, "[INVALID FILE] %s\n", file_queue[i]);
				status = 1;
			}
		}
	}
	else
	{
		// 0. 切换到子目录
		if (chdir(work_dir) == -1)
		{
			printf("chdir ERROR\n");
			return 1;
		}

		// printf("debug %s\n", work_dir);
		// 1. 遍历目录, 得到目录下面的所有文件
		DIR *dir = opendir("./");
		if (!dir)
		{
			printf("opendir ERROR\n");
			return 1;
		}

		struct dirent *entry;
		while ((entry = readdir(dir)) != NULL)
		{
			if (!has_ncm_extension(entry->d_name))
				continue;
			count++;
		}

		file_name = malloc(sizeof(char *) * count);
		if (count && !file_name) {
			closedir(dir);
			return 1;
		}
		int index = 0;

		rewinddir(dir);
		while (index < count && (entry = readdir(dir)) != NULL)
		{
			if (!has_ncm_extension(entry->d_name))
				continue;
			file_name[index] = strdup(entry->d_name);
			if (!file_name[index]) {
				status = 1;
				break;
			}
			index++;
		}
		count = index;
		closedir(dir);
	}

	if (count == 0) {
		free(file_name);
		return status;
	}
	if (thread_nums > count)
		thread_nums = count;

	pthread_t threads[MAX_THREADS];
	ThreadArgs args[MAX_THREADS];
	int range_off = 0;
	for (int i = 0; i < thread_nums; i++)
	{
		int range_len = count / thread_nums + (i < count % thread_nums);
		args[i].file_name = file_name;
		args[i].left = range_off;
		args[i].right = range_off + range_len;
		args[i].delete_source = delete_source;
		args[i].failed = 0;

		if (pthread_create(&threads[i], NULL, thread_function, &args[i]) != 0) {
			perror("Failed to create thread");
			return 1;
		}

		range_off += range_len;
	}

	// 等待所有线程完成
	for (int i = 0; i < thread_nums; ++i)
	{
		if (pthread_join(threads[i], NULL) != 0)
		{
			perror("Failed to join thread");
			return 1;
		}
		status |= args[i].failed;
	}

	// 释放内存
	if (is_dir)
		for (int i = 0; i < count; i++)
			free(file_name[i]);
	free(file_name);
END:
	return status;
}

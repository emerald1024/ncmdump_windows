网易云 NCM 文件转 MP3/FLAC 工具
=======


Windows 和 macOS 终端工具，支持批量转换和多线程。图形界面仅支持 Windows。

# 编译

1. 下载本项目

   ```bash
   git clone git@github.com:luchao2424631502/ncmdump_windows.git
   ```

2. 编译

   - Windows：使用带 GCC、make 和 windres 的 MSYS2/MinGW 环境。默认构建 `ncm2dump.exe` 和 `ncm2dump_gui.exe`。
   - macOS：使用 Xcode Command Line Tools（尚未安装时运行 `xcode-select --install`）。默认只构建 `ncm2dump`，无需安装额外库。

   ```bash
   cd ncmdump_windows
   make
   ```

# 使用

单文件转换默认输出到当前目录，`-d` 模式输出到指定目录。macOS 下已存在的输出文件不会被覆盖。默认保留源文件。

1. 直接使用 ./ncm2dump xxx.ncm

   * 转换单个ncm文件 

     `./ncm2dump test.ncm`

   * 转换多个ncm文件 

     `./ncm2dump test1.ncm test2.ncm test3.ncm`

   * 批量转换目录下ncm文件 

     `./ncm2dump -d ~/Downloads/`

   * 开启多线程转换

     `./ncm2dump -j8 -d ~/Downloads/`

```bash
Usage ./ncm2dump [OPTIONS] FILES
Convert CloudMusic ncm files to mp3/flac files

Examples:
        ncm2dump test.ncm
        ncm2dump test1.ncm test2.ncm test3.ncm
        ncm2dump -d ./download/
        ncm2dump -j 6 -d ./download/

Options:
        -h                   display HELP and EXIT
        -j [N]               start N threads to convert
        -d <Directory>       batch convert ncm in a specified <directory>
        -x                   delete source ncm file after successful conversion
```

# 3-rd LIB使用

* [cJSON库](https://github.com/DaveGamble/cJSON/tree/master)
* [base64库](https://github.com/jwerle/b64.c/tree/master)
* [AES库](https://github.com/kokke/tiny-AES-c)
* [C线程池库](https://github.com/Pithikos/C-Thread-Pool/tree/master)

# NCM解密参考

1. ncmdump.py https://github.com/QCloudHao/ncmdump/blob/master/ncmdump.py
2. ncm文件格式 https://github.com/charlotte-xiao/NCM2MP3
3. [blog](https://www.cnblogs.com/cyx-b/p/13443003.html#%E9%9F%B3%E9%A2%91%E7%9F%A5%E8%AF%86%E7%AE%80%E4%BB%8B)

# 注

方便在windows上用网易云下歌后直接批量转换格式。

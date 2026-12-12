CC=gcc
CFLAGS ?= -O2
INCLUDE=-I./include/
LIBS=-lws2_32 -luser32 -lgdi32 -lshell32 -lole32 -luuid -lcomctl32

# 源文件
CORE_SRC=src/aes.c src/dump_windows.c src/cJSON.c src/encode.c src/decode.c src/buffer.c src/thpool.c
CLI_SRC=$(CORE_SRC) src/ncm.c
GUI_SRC=$(CORE_SRC) gui/gui_main.c gui/gui_window.c gui/gui_handler.c gui/gui_worker.c gui/gui_table.c gui/resource.o
HEADERS=$(wildcard include/*.h)

.PHONY: all cli gui clean

ifeq ($(OS),Windows_NT)
CLI_TARGET=ncm2dump.exe
GUI_TARGET=ncm2dump_gui.exe
all: cli gui
else
CLI_TARGET=ncm2dump
all: cli
endif

cli: $(CLI_TARGET)
	@echo "CLI 构建完成: $(CLI_TARGET)"

$(CLI_TARGET): $(CLI_SRC) $(HEADERS) Makefile
	$(CC) $(CPPFLAGS) $(INCLUDE) $(CFLAGS) $(CLI_SRC) $(LDFLAGS) -lpthread -o $@

ifeq ($(OS),Windows_NT)
gui: $(GUI_TARGET)
	@echo "GUI 构建完成: $(GUI_TARGET)"

gui/resource.o: gui/resource.rc
	windres gui/resource.rc -o gui/resource.o

$(GUI_TARGET): $(GUI_SRC) $(HEADERS) gui/gui.h Makefile
	$(CC) $(CPPFLAGS) $(INCLUDE) $(CFLAGS) -mwindows $(GUI_SRC) $(LDFLAGS) $(LIBS) -lpthread -o $@
else
gui:
	@echo "The Win32 GUI is only supported on Windows."
	@exit 1
endif

clean:
	rm -f ncm2dump ncm2dump.exe ncm2dump_gui ncm2dump_gui.exe gui/resource.o

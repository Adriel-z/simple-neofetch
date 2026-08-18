# simple-neofetch — a neofetch clone in C++17 (single-file, single-binary)
#
# 常用命令:
#   make           编译（生成 ./simple-neofetch）
#   make install   安装到 /usr/local/bin（可 DESTDIR= PREFIX= 定制）
#   make uninstall 卸载
#   make clean     清理编译产物
#
# 例如安装到 /usr/bin:
#   sudo make install PREFIX=/usr

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
PREFIX   ?= /usr/local
BINDIR   ?= $(PREFIX)/bin

TARGET   := simple-neofetch
SRC      := src/simple-neofetch.cpp

all: $(TARGET)

$(TARGET): $(SRC)
	$(CXX) $(CXXFLAGS) -o $@ $<

install: $(TARGET)
	install -Dm755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all install uninstall clean

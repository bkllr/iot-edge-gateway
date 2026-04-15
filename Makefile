# Industrial Edge Gateway Makefile
# Project: edge-gateway

# 项目名称
PROJECT_NAME := edge-gateway

# 平台选择：make PLATFORM=imx6ull 进行交叉编译
PLATFORM ?= host

# 平台特定设置（需要在编译器设置之前）
ifeq ($(PLATFORM),imx6ull)
    CROSS_COMPILE ?= arm-linux-gnueabihf-
    PLATFORM_CFLAGS += -DUSE_DHT11
    SYSROOT ?= $(CURDIR)/sysroot-arm
    # ARM sysroot 库路径
    PLATFORM_CFLAGS += -I"$(SYSROOT)/usr/local/include"
    PLATFORM_LDFLAGS += -L"$(SYSROOT)/usr/local/lib" -Wl,-rpath,"$(SYSROOT)/usr/local/lib"
    # 覆盖 open62541 路径为 sysroot
    OPEN62541_PREFIX := $(SYSROOT)/usr/local
else
    # open62541 本地安装路径
    OPEN62541_PREFIX := /home/llr/.local/usr/local
endif

# 编译器设置（支持交叉编译）
CROSS_COMPILE ?=
CC := $(CROSS_COMPILE)gcc

# 检测 open62541
OPEN62541_EXISTS := $(shell [ -f "$(OPEN62541_PREFIX)/lib/libopen62541.so" ] || [ -f "$(OPEN62541_PREFIX)/lib/libopen62541.a" ] && echo 1 || echo 0)

# 编译选项
CFLAGS := -Wall -Wextra -g -O2
CFLAGS += -Iinclude -Isrc/core -Isrc/protocol -Isrc/cloud -Isrc/driver -Isrc/ota -Isrc/web
CFLAGS += -I"$(OPEN62541_PREFIX)/include"
CFLAGS += $(PLATFORM_CFLAGS)

# 基础链接选项
LDFLAGS := -lpthread -lm
LDFLAGS += $(PLATFORM_LDFLAGS)

# open62541 配置
ifeq ($(OPEN62541_EXISTS),1)
    CFLAGS += -DHAS_OPEN62541
    # 检测是否为 amalgamation 模式（单文件 open62541.h）
    ifeq ($(shell [ -f "$(OPEN62541_PREFIX)/include/open62541.h" ] && [ ! -d "$(OPEN62541_PREFIX)/include/open62541" ] && echo 1 || echo 0),1)
        CFLAGS += -DUA_ENABLE_AMALGAMATION
    endif
    LDFLAGS += -L"$(OPEN62541_PREFIX)/lib" -lopen62541 -Wl,-rpath,"$(OPEN62541_PREFIX)/lib"
    $(info OPC UA support: enabled)
else
    CFLAGS += -DNO_OPEN62541
    $(info OPC UA support: disabled (open62541 not found))
endif

# 检测 libmodbus
LIBMODBUS_CFLAGS := $(shell pkg-config --cflags libmodbus 2>/dev/null)
LIBMODBUS_LIBS := $(shell pkg-config --libs libmodbus 2>/dev/null)

ifeq ($(LIBMODBUS_LIBS),)
    # pkg-config 未检测到，检查库文件是否存在
    ifeq ($(PLATFORM),imx6ull)
        # 交叉编译时从 sysroot 检测
        ifeq ($(shell [ -f "$(SYSROOT)/usr/local/lib/libmodbus.so" ] || [ -f "$(SYSROOT)/usr/local/lib/libmodbus.a" ] && echo 1 || echo 0),1)
            CFLAGS += -DHAS_LIBMODBUS
            LIBMODBUS_LIBS := -lmodbus
        else
            LIBMODBUS_CFLAGS :=
            LIBMODBUS_LIBS :=
            CFLAGS += -DNO_LIBMODBUS
        endif
    else
        ifeq ($(shell [ -f /usr/lib/x86_64-linux-gnu/libmodbus.so ] || [ -f /usr/lib/libmodbus.so ] || [ -f /usr/local/lib/libmodbus.so ] && echo 1 || echo 0),1)
            LIBMODBUS_CFLAGS :=
            LIBMODBUS_LIBS := -lmodbus
        else
            LIBMODBUS_CFLAGS :=
            LIBMODBUS_LIBS :=
            CFLAGS += -DNO_LIBMODBUS
        endif
    endif
else
    CFLAGS += -DHAS_LIBMODBUS
endif

CFLAGS += $(LIBMODBUS_CFLAGS)
LDFLAGS += $(LIBMODBUS_LIBS)

# 检测 paho-mqtt 库
ifeq ($(PLATFORM),imx6ull)
    # 交叉编译时从 sysroot 检测
    PAHO_MQTT_EXISTS := $(shell [ -f "$(SYSROOT)/usr/local/lib/libpaho-mqtt3c.so" ] || [ -f "$(SYSROOT)/usr/local/lib/libpaho-mqtt3c.a" ] && echo 1 || echo 0)
else
    PAHO_MQTT_EXISTS := $(shell [ -f /usr/local/lib/libpaho-mqtt3c.so ] || [ -f /usr/lib/libpaho-mqtt3c.so ] || [ -f /usr/lib/x86_64-linux-gnu/libpaho-mqtt3c.so ] || pkg-config --exists paho-mqtt3c 2>/dev/null && echo 1 || echo 0)
endif

ifeq ($(PAHO_MQTT_EXISTS),1)
    LDFLAGS += -lpaho-mqtt3c
    $(info MQTT support: enabled)
else
    CFLAGS += -DNO_MQTT
    $(info MQTT support: disabled (paho-mqtt library not found))
endif

# 检测 SQLite3
ifeq ($(PLATFORM),imx6ull)
    # 交叉编译时从 sysroot 检测
    SQLITE3_EXISTS := $(shell [ -f "$(SYSROOT)/usr/local/lib/libsqlite3.so" ] || [ -f "$(SYSROOT)/usr/local/lib/libsqlite3.a" ] || [ -f "$(SYSROOT)/usr/lib/libsqlite3.so" ] && echo 1 || echo 0)
else
    SQLITE3_EXISTS := $(shell pkg-config --exists sqlite3 2>/dev/null && echo 1 || echo 0)
endif

ifeq ($(SQLITE3_EXISTS),1)
    LDFLAGS += -lsqlite3
    CFLAGS += -DHAS_SQLITE3
    $(info SQLite3 support: enabled)
else
    CFLAGS += -DNO_SQLITE3
    $(info SQLite3 support: disabled (sqlite3 library not found))
endif

# 目录设置
SRC_DIR := src
BUILD_DIR := build
BIN_DIR := bin

# 源文件和目标文件
SOURCES := $(shell find $(SRC_DIR) -name "*.c")
OBJECTS := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(SOURCES))

# 可执行文件
TARGET := $(BIN_DIR)/$(PROJECT_NAME)

# 安装路径
PREFIX := /usr/local
INSTALL_DIR := $(PREFIX)/bin

# 详细输出控制（make V=1 显示详细命令）
ifeq ($(V),1)
    Q :=
    VERBOSE :=
else
    Q := @
    VERBOSE := echo "  $(1)  $(2)"
endif

# 默认目标
.PHONY: all clean install

all: $(TARGET)

# 创建目录
$(BUILD_DIR):
	$(Q)mkdir -p $(BUILD_DIR)
	$(Q)mkdir -p $(BUILD_DIR)/core
	$(Q)mkdir -p $(BUILD_DIR)/protocol
	$(Q)mkdir -p $(BUILD_DIR)/cloud
	$(Q)mkdir -p $(BUILD_DIR)/driver
	$(Q)mkdir -p $(BUILD_DIR)/ota
	$(Q)mkdir -p $(BUILD_DIR)/web

$(BIN_DIR):
	$(Q)mkdir -p $(BIN_DIR)

# 编译规则
$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(call VERBOSE,CC,$@)
	$(Q)$(CC) $(CFLAGS) -c $< -o $@

# 链接规则
$(TARGET): $(OBJECTS) | $(BIN_DIR)
	$(call VERBOSE,LD,$@)
	$(Q)$(CC) $(OBJECTS) -o $@ $(LDFLAGS)

# 清理
clean:
	$(call VERBOSE,CLEAN,removing build files)
	$(Q)rm -rf $(BUILD_DIR) $(BIN_DIR)

# 安装
install: $(TARGET)
	$(call VERBOSE,INSTALL,$(TARGET) -> $(INSTALL_DIR))
	$(Q)install -d $(INSTALL_DIR)
	$(Q)install -m 755 $(TARGET) $(INSTALL_DIR)

# 打印调试信息（调试用）
print-vars:
	@echo "CC: $(CC)"
	@echo "CFLAGS: $(CFLAGS)"
	@echo "LDFLAGS: $(LDFLAGS)"
	@echo "SOURCES: $(SOURCES)"
	@echo "OBJECTS: $(OBJECTS)"

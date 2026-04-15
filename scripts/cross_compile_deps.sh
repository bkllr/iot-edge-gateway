#!/bin/bash
#
# 交叉编译依赖库搭建脚本
# 目标平台: 野火 i.MX6ULL Pro (ARM Cortex-A7, armhf)
#
# 本脚本用于搭建 edge-gateway 项目的交叉编译环境，自动下载并交叉编译以下依赖库:
# - libmodbus: Modbus 协议库
# - paho.mqtt.c: MQTT 客户端库
# - open62541: OPC UA 开源实现库
#
# 使用方法:
#   1. 确保有网络连接
#   2. 执行: chmod +x scripts/cross_compile_deps.sh
#   3. 执行: ./scripts/cross_compile_deps.sh
#   4. 编译完成后，使用提示的命令编译主项目
#

set -e

# ============================================
# 变量定义
# ============================================
CROSS_COMPILE=arm-linux-gnueabihf-
SYSROOT=$PWD/sysroot-arm
JOBS=$(nproc)

# 颜色定义（用于输出美化）
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# ============================================
# 函数定义
# ============================================

# 打印带颜色的信息
info() {
    echo -e "${GREEN}[INFO]${NC} $1"
}

warn() {
    echo -e "${YELLOW}[WARN]${NC} $1"
}

error() {
    echo -e "${RED}[ERROR]${NC} $1"
}

# 安装交叉编译工具链
install_toolchain() {
    info "========================================"
    info "步骤 1: 安装交叉编译工具链"
    info "========================================"
    
    sudo apt-get update
    sudo apt-get install -y gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf \
        cmake build-essential git autoconf libtool
    
    info "交叉编译工具链安装完成"
    ${CROSS_COMPILE}gcc --version
}

# 创建 sysroot 目录结构
prepare_sysroot() {
    info "========================================"
    info "步骤 2: 准备 sysroot 目录结构"
    info "========================================"
    
    mkdir -p $SYSROOT/usr/local/{lib,include,bin}
    info "sysroot 目录创建完成: $SYSROOT"
}

# 交叉编译 libmodbus
build_libmodbus() {
    info "========================================"
    info "步骤 3: 交叉编译 libmodbus"
    info "========================================"
    
    local SRC_DIR="libmodbus"
    
    # 如果目录已存在，先删除
    if [ -d "$SRC_DIR" ]; then
        warn "libmodbus 目录已存在，正在删除..."
        rm -rf $SRC_DIR
    fi
    
    info "正在克隆 libmodbus 源码..."
    git clone https://github.com/stephane/libmodbus.git
    
    cd libmodbus
    
    info "正在生成配置脚本..."
    ./autogen.sh
    
    info "正在配置 (host=arm-linux-gnueabihf)..."
    ./configure --host=arm-linux-gnueabihf --prefix=$SYSROOT/usr/local --disable-tests
    
    info "正在编译 (使用 $JOBS 个并行任务)..."
    make -j$JOBS
    
    info "正在安装到 sysroot..."
    make install
    
    cd ..
    info "libmodbus 交叉编译完成!"
}

# 交叉编译 paho.mqtt.c
build_paho_mqtt() {
    info "========================================"
    info "步骤 4: 交叉编译 paho.mqtt.c"
    info "========================================"
    
    local SRC_DIR="paho.mqtt.c"
    
    # 如果目录已存在，先删除
    if [ -d "$SRC_DIR" ]; then
        warn "paho.mqtt.c 目录已存在，正在删除..."
        rm -rf $SRC_DIR
    fi
    
    info "正在克隆 paho.mqtt.c 源码..."
    git clone https://github.com/eclipse/paho.mqtt.c.git
    
    cd paho.mqtt.c
    
    info "正在创建构建目录..."
    mkdir -p build
    cd build
    
    info "正在运行 CMake 配置..."
    cmake .. \
        -DCMAKE_C_COMPILER=arm-linux-gnueabihf-gcc \
        -DCMAKE_INSTALL_PREFIX=$SYSROOT/usr/local \
        -DPAHO_WITH_SSL=OFF \
        -DPAHO_BUILD_SAMPLES=OFF \
        -DPAHO_BUILD_DOCUMENTATION=OFF
    
    info "正在编译 (使用 $JOBS 个并行任务)..."
    make -j$JOBS
    
    info "正在安装到 sysroot..."
    make install
    
    cd ../..
    info "paho.mqtt.c 交叉编译完成!"
}

# 交叉编译 open62541
build_open62541() {
    info "========================================"
    info "步骤 5: 交叉编译 open62541"
    info "========================================"
    
    local SRC_DIR="open62541"
    
    # 如果目录已存在，先删除
    if [ -d "$SRC_DIR" ]; then
        warn "open62541 目录已存在，正在删除..."
        rm -rf $SRC_DIR
    fi
    
    info "正在克隆 open62541 源码..."
    git clone https://github.com/open62541/open62541.git
    
    cd open62541
    
    info "切换到稳定版本 v1.3.17..."
    git checkout v1.3.17
    
    info "正在创建构建目录..."
    mkdir -p build
    cd build
    
    info "正在运行 CMake 配置..."
    cmake .. \
        -DCMAKE_C_COMPILER=arm-linux-gnueabihf-gcc \
        -DCMAKE_INSTALL_PREFIX=$SYSROOT/usr/local \
        -DUA_ENABLE_AMALGAMATION=ON \
        -DBUILD_SHARED_LIBS=ON
    
    info "正在编译 (使用 $JOBS 个并行任务)..."
    make -j$JOBS
    
    info "正在安装到 sysroot..."
    make install
    
    cd ../..
    info "open62541 交叉编译完成!"
}

# 显示编译结果和使用说明
show_summary() {
    info "========================================"
    info "交叉编译环境搭建完成!"
    info "========================================"
    
    echo ""
    echo "已安装的库文件:"
    echo "  - libmodbus:    $SYSROOT/usr/local/lib"
    echo "  - paho.mqtt.c:  $SYSROOT/usr/local/lib"
    echo "  - open62541:    $SYSROOT/usr/local/lib"
    echo ""
    echo "头文件目录: $SYSROOT/usr/local/include"
    echo ""
    
    info "现在可以使用以下命令编译 edge-gateway 项目:"
    echo ""
    echo "  make clean"
    echo "  make PLATFORM=imx6ull SYSROOT=$SYSROOT"
    echo ""
    
    info "或者手动指定交叉编译器:"
    echo ""
    echo "  export CROSS_COMPILE=arm-linux-gnueabihf-"
    echo "  export SYSROOT=$SYSROOT"
    echo "  make"
    echo ""
}

# ============================================
# 主程序
# ============================================

main() {
    echo ""
    echo "╔════════════════════════════════════════════════════════════╗"
    echo "║     edge-gateway 交叉编译环境搭建脚本                      ║"
    echo "║     目标平台: 野火 i.MX6ULL Pro (ARM Cortex-A7)            ║"
    echo "╚════════════════════════════════════════════════════════════╝"
    echo ""
    
    info "工作目录: $PWD"
    info "sysroot 目录: $SYSROOT"
    info "并行编译任务数: $JOBS"
    echo ""
    
    # 检查是否在项目根目录
    if [ ! -f "Makefile" ] && [ ! -d "src" ]; then
        error "请在 edge-gateway 项目根目录下运行此脚本"
        exit 1
    fi
    
    # 执行各个步骤
    install_toolchain
    prepare_sysroot
    build_libmodbus
    build_paho_mqtt
    build_open62541
    
    # 显示总结
    show_summary
}

# 运行主程序
main

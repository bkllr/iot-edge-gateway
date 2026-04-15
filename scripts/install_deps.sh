#!/bin/bash
# ============================================
# Industrial Edge Gateway - 依赖安装脚本
# 支持 Ubuntu/Debian 系统
# ============================================

set -e

echo "=========================================="
echo " Industrial Edge Gateway - 依赖安装"
echo "=========================================="

# 检测是否为root
if [ "$EUID" -ne 0 ]; then
    SUDO="sudo"
else
    SUDO=""
fi

echo "[1/5] 更新软件源..."
$SUDO apt-get update -qq

echo "[2/5] 安装基础编译工具..."
$SUDO apt-get install -y build-essential pkg-config git

echo "[3/5] 安装 libmodbus..."
if pkg-config --exists libmodbus 2>/dev/null; then
    echo "  libmodbus 已安装 ($(pkg-config --modversion libmodbus))"
else
    $SUDO apt-get install -y libmodbus-dev || {
        echo "  apt安装失败，尝试源码编译..."
        cd /tmp
        git clone https://github.com/stephane/libmodbus.git
        cd libmodbus
        ./autogen.sh
        ./configure
        make
        $SUDO make install
        $SUDO ldconfig
        cd -
    }
fi

echo "[4/5] 安装 paho.mqtt.c..."
if [ -f /usr/local/lib/libpaho-mqtt3c.so ] || [ -f /usr/lib/libpaho-mqtt3c.so ] || dpkg -l libpaho-mqtt-dev 2>/dev/null | grep -q "^ii"; then
    echo "  paho.mqtt.c 已安装"
else
    echo "  源码编译安装 paho.mqtt.c..."
    cd /tmp
    git clone https://github.com/eclipse/paho.mqtt.c.git
    cd paho.mqtt.c
    make
    $SUDO make install
    $SUDO ldconfig
    cd -
fi

echo "[5/6] 安装 SQLite3..."
if pkg-config --exists sqlite3 2>/dev/null; then
    echo "  SQLite3 已安装 ($(pkg-config --modversion sqlite3))"
else
    $SUDO apt-get install -y libsqlite3-dev
fi

echo "[6/6] 检查 open62541 (OPC UA)..."
if find /usr/local/include /usr/include ~/.local/usr/local/include -name "open62541" -type d 2>/dev/null | head -1 | grep -q .; then
    echo "  open62541 已安装"
else
    echo "  源码编译安装 open62541..."
    cd /tmp
    git clone https://github.com/open62541/open62541.git
    cd open62541
    mkdir -p build_dir && cd build_dir
    cmake .. -DBUILD_SHARED_LIBS=ON -DUA_ENABLE_AMALGAMATION=ON
    make -j$(nproc)
    $SUDO make install
    $SUDO ldconfig
    cd -
fi

echo ""
echo "=========================================="
echo " 所有依赖安装完成！"
echo " 可以执行 make 编译项目"
echo "=========================================="

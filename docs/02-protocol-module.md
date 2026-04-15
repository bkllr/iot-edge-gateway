# 协议模块技术文档

## 目录
1. [Modbus TCP服务端 (modbus_tcp_server)](#1-modbus-tcp服务端-modustcpserver)
2. [Modbus TCP客户端 (modbus_tcp_client)](#2-modbus-tcp客户端-modbustcpclient)
3. [Modbus RTU主站 (modbus_rtu_master)](#3-modbus-rtu主站-modbusrtumaster)
4. [协议转换引擎 (protocol_converter)](#4-协议转换引擎-protocolconverter)
5. [OPC UA服务端 (opcua_server)](#5-opc-ua服务端-opcuaserver)

---

## 1. Modbus TCP服务端 (modbus_tcp_server)

### 1.1 模块概述

Modbus TCP服务端模块使边缘网关作为Modbus服务器运行，允许上位机系统（如SCADA、MES、组态软件）通过Modbus TCP协议读取网关采集的数据。

**核心功能**：
- 监听指定端口，接受客户端连接
- 支持多客户端并发访问
- 从data_model读取数据响应请求
- 支持线圈写入操作（控制命令）

### 1.2 架构设计

```
┌─────────────────────────────────────────────────────────────┐
│                    Modbus TCP Server                         │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│   SCADA/MES ──TCP:1502──┐                                   │
│   组态软件               │                                   │
│                         ▼                                   │
│              ┌─────────────────────┐                        │
│              │   TCP Server        │                        │
│              │   (监听线程)         │                        │
│              └──────────┬──────────┘                        │
│                         │                                   │
│              ┌──────────┴──────────┐                        │
│              │   客户端连接池       │                        │
│              │   (最多5个连接)      │                        │
│              └──────────┬──────────┘                        │
│                         │                                   │
│              ┌──────────┴──────────┐                        │
│              │   Modbus协议解析     │                        │
│              │   (功能码处理)       │                        │
│              └──────────┬──────────┘                        │
│                         │                                   │
│                         ▼                                   │
│              ┌─────────────────────┐                        │
│              │   data_model        │                        │
│              │   (寄存器读写)       │                        │
│              └─────────────────────┘                        │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

### 1.3 支持的Modbus功能码

| 功能码 | 名称 | 说明 |
|--------|------|------|
| 0x01 | 读线圈 | 读取线圈状态（布尔值） |
| 0x02 | 读离散输入 | 读取离散输入状态 |
| 0x03 | 读保持寄存器 | 读取保持寄存器（16位） |
| 0x04 | 读输入寄存器 | 读取输入寄存器 |
| 0x05 | 写单个线圈 | 写入单个线圈 |
| 0x06 | 写单个寄存器 | 写入单个保持寄存器 |
| 0x0F | 写多个线圈 | 批量写入线圈 |
| 0x10 | 写多个寄存器 | 批量写入保持寄存器 |

### 1.4 API接口说明

```c
/**
 * @brief 初始化 Modbus TCP 服务端
 * @return EG_OK 成功，其他错误码失败
 * @note 读取gateway.ini中[modbus_tcp]段配置
 */
int modbus_tcp_server_init(void);

/**
 * @brief 启动服务端线程
 * @return EG_OK 成功
 * @note 创建监听线程和连接处理线程
 */
int modbus_tcp_server_start(void);

/**
 * @brief 停止服务端
 * @note 关闭所有连接，停止线程
 */
void modbus_tcp_server_stop(void);

/**
 * @brief 获取当前连接数
 * @return 当前活跃连接数
 */
int modbus_tcp_server_get_connections(void);
```

### 1.5 配置参数

在`gateway.ini`的`[modbus_tcp]`段配置：

| 参数 | 说明 | 默认值 | 范围 |
|------|------|--------|------|
| `ip` | 监听地址 | 0.0.0.0 | IP地址 |
| `port` | 监听端口 | 1502 | 1-65535 |
| `max_connections` | 最大连接数 | 5 | 1-10 |

### 1.6 使用示例

```c
#include "modbus_tcp_server.h"
#include "logger.h"

void start_modbus_server(void) {
    // 初始化（自动读取配置）
    int ret = modbus_tcp_server_init();
    if (ret != EG_OK) {
        LOG_E("Failed to init Modbus TCP server");
        return;
    }
    
    // 启动服务
    ret = modbus_tcp_server_start();
    if (ret != EG_OK) {
        LOG_E("Failed to start Modbus TCP server");
        return;
    }
    
    LOG_I("Modbus TCP server started on port 1502");
}

void check_connections(void) {
    int count = modbus_tcp_server_get_connections();
    LOG_I("Current Modbus connections: %d", count);
}
```

### 1.7 数据映射

SCADA系统通过以下地址访问网关数据：

| Modbus地址 | 数据内容 | 说明 |
|-----------|---------|------|
| 40001-40016 | 温湿度传感器 | 保持寄存器0x0000-0x000F |
| 40017-40032 | 压力传感器 | 保持寄存器0x0010-0x001F |
| 40257-40512 | RTU从站数据 | 保持寄存器0x0100-0x01FF |
| 40513-40768 | TCP客户端数据 | 保持寄存器0x0200-0x02FF |

**地址转换公式**：Modbus地址 = 40001 + 寄存器地址

### 1.8 注意事项

1. **端口冲突**：确保1502端口未被其他程序占用
2. **防火墙**：检查系统防火墙是否允许1502端口访问
3. **并发安全**：多客户端同时写入同一寄存器时，最后写入的值生效
4. **连接管理**：超过max_connections时，新连接将被拒绝
5. **超时处理**：客户端长时间无操作，连接会被自动清理

---

## 2. Modbus TCP客户端 (modbus_tcp_client)

### 2.1 模块概述

Modbus TCP客户端模块使边缘网关作为客户端主动连接远程Modbus TCP设备（如PLC、远程IO模块、其他网关），周期性读取数据并存储到data_model。

**核心功能**：
- 主动连接远程Modbus TCP设备
- 自动重连机制（指数退避）
- 周期性轮询读取数据
- 支持写入远程设备寄存器

### 2.2 架构设计

```
┌─────────────────────────────────────────────────────────────┐
│                    Modbus TCP Client                         │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│  ┌─────────────────────────────────────────────────────┐   │
│  │              轮询线程 (tcp_client_thread)            │   │
│  ├─────────────────────────────────────────────────────┤   │
│  │                                                     │   │
│  │  ┌─────────────┐    连接失败    ┌─────────────┐    │   │
│  │  │  连接状态   │───────────────▶│  指数退避   │    │   │
│  │  │ 检查       │                │  重连等待   │    │   │
│  │  └──────┬──────┘                └─────────────┘    │   │
│  │         │ 连接成功                                   │   │
│  │         ▼                                          │   │
│  │  ┌─────────────┐    读取失败    ┌─────────────┐    │   │
│  │  │ 读取寄存器  │───────────────▶│ 错误计数+1  │    │   │
│  │  │            │                │ 连续3次断开 │    │   │
│  │  └──────┬──────┘                └─────────────┘    │   │
│  │         │ 读取成功                                   │   │
│  │         ▼                                          │   │
│  │  ┌─────────────┐                                   │   │
│  │  │ 写入data_   │                                   │   │
│  │  │ model       │                                   │   │
│  │  └─────────────┘                                   │   │
│  │                                                     │   │
│  └─────────────────────────────────────────────────────┘   │
│                            │                                │
│                            ▼                                │
│              ┌─────────────────────┐                        │
│              │   远程PLC/设备       │                        │
│              │   TCP:502            │                        │
│              └─────────────────────┘                        │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

### 2.3 核心数据结构

```c
typedef struct {
    modbus_t *ctx;                    // libmodbus上下文
    pthread_t thread;                 // 轮询线程
    pthread_mutex_t ctx_lock;         // 上下文操作锁
    volatile int running;             // 运行标志
    volatile int connected;           // 连接状态
    
    // 配置参数
    bool enable;                      // 是否启用
    char remote_host[64];             // 远程主机
    int remote_port;                  // 远程端口
    int slave_id;                     // 从站ID
    int read_start_addr;              // 读取起始地址
    int read_count;                   // 读取数量
    int poll_interval_ms;             // 轮询间隔
    int timeout_ms;                   // 超时时间
    int reconnect_interval_ms;        // 重连间隔
    
    // 统计信息
    int success_count;                // 成功次数
    int error_count;                  // 错误次数
} tcp_client_t;
```

### 2.4 自动重连机制

**指数退避策略**：
```
初始重连间隔: 5000ms
第1次失败: 5000ms 后重试
第2次失败: 10000ms 后重试
第3次失败: 20000ms 后重试
第4次及以后: 30000ms 后重试（上限）
连接成功: 重置为 5000ms
```

**容错设计**：
- 单次读取失败：记录错误，继续下次轮询
- 连续3次失败：断开连接，进入重连流程
- 避免频繁重连导致网络拥塞

### 2.5 API接口说明

```c
/**
 * @brief 初始化 Modbus TCP 客户端
 * @return EG_OK 成功
 * @note 读取gateway.ini配置，创建modbus上下文
 */
int modbus_tcp_client_init(void);

/**
 * @brief 启动轮询线程
 * @return EG_OK 成功
 */
int modbus_tcp_client_start(void);

/**
 * @brief 停止客户端
 * @note 停止线程，关闭连接，释放资源
 */
void modbus_tcp_client_stop(void);

/**
 * @brief 获取连接状态
 * @return true 已连接，false 未连接
 */
bool modbus_tcp_client_is_connected(void);

/**
 * @brief 手动写入远程从站寄存器
 * @param start_addr 起始地址
 * @param count 写入数量
 * @param values 数据数组
 * @return EG_OK 成功，其他错误码失败
 * @note 仅在连接状态下有效
 */
int modbus_tcp_client_write_registers(int start_addr, int count, const uint16_t *values);
```

### 2.6 配置参数

在`gateway.ini`的`[modbus_tcp_client]`段配置：

| 参数 | 说明 | 默认值 | 范围 |
|------|------|--------|------|
| `enable` | 是否启用 | false | true/false |
| `remote_host` | 远程设备IP | 127.0.0.1 | 有效IP |
| `remote_port` | 远程端口 | 502 | 1-65535 |
| `slave_id` | 从站ID | 1 | 1-247 |
| `read_start_addr` | 读取起始地址 | 0 | 0-65535 |
| `read_count` | 读取寄存器数量 | 10 | 1-256 |
| `poll_interval_ms` | 轮询间隔 | 2000 | ≥100ms |
| `timeout_ms` | 通信超时 | 1000 | ≥100ms |
| `reconnect_interval_ms` | 重连间隔 | 5000 | ≥1000ms |

### 2.7 使用示例

#### 示例1：基础使用

```c
#include "modbus_tcp_client.h"
#include "logger.h"

void init_tcp_client(void) {
    // 初始化
    int ret = modbus_tcp_client_init();
    if (ret != EG_OK) {
        LOG_W("Modbus TCP client not available");
        return;
    }
    
    // 启动
    ret = modbus_tcp_client_start();
    if (ret != EG_OK) {
        LOG_E("Failed to start Modbus TCP client");
        return;
    }
    
    LOG_I("Modbus TCP client started");
}

void check_and_write(void) {
    // 检查连接状态
    if (modbus_tcp_client_is_connected()) {
        // 写入远程寄存器
        uint16_t values[2] = {100, 200};
        int ret = modbus_tcp_client_write_registers(0, 2, values);
        if (ret == EG_OK) {
            LOG_I("Write successful");
        } else {
            LOG_E("Write failed");
        }
    } else {
        LOG_W("Not connected to remote device");
    }
}
```

#### 示例2：配置示例

```ini
[modbus_tcp_client]
enable = true
remote_host = 192.168.1.100
remote_port = 502
slave_id = 1
read_start_addr = 0
read_count = 10
poll_interval_ms = 2000
timeout_ms = 1000
reconnect_interval_ms = 5000
```

### 2.8 数据映射

读取的数据存储在data_model的以下地址：

| data_model地址 | 说明 |
|---------------|------|
| 0x0200 - 0x0209 | TCP客户端读取的前10个寄存器 |
| 0x020A - 0x02FF | 扩展数据区域 |

**数据流向**：
```
远程PLC寄存器0-9 ──读取──▶ 网关 ──写入──▶ data_model 0x0200-0x0209
```

### 2.9 注意事项

1. **启用控制**：通过`enable`参数控制是否启用，禁用时不占用资源
2. **线程安全**：`ctx_lock`保护modbus上下文，避免多线程冲突
3. **数据范围**：`read_count`超过256会被限制为256
4. **模拟模式**：未安装libmodbus时，自动生成模拟数据
5. **资源释放**：`stop()`函数会正确释放所有资源

---

## 3. Modbus RTU主站 (modbus_rtu_master)

### 3.1 模块概述

Modbus RTU主站模块通过串口与多个Modbus RTU从站设备通信，支持轮询多个从站地址，实现串口设备的统一接入。

**核心功能**：
- 串口参数配置（波特率、数据位、校验、停止位）
- 多从站轮询（最多支持多个从站地址）
- 支持模拟模式（无硬件时测试）
- 每个从站独立统计（成功/错误计数）

### 3.2 架构设计

```
┌─────────────────────────────────────────────────────────────┐
│                    Modbus RTU Master                         │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│  ┌─────────────────────────────────────────────────────┐   │
│  │              轮询线程 (rtu_master_thread)            │   │
│  ├─────────────────────────────────────────────────────┤   │
│  │                                                     │   │
│  │  for each slave in slave_addresses:                │   │
│  │      ┌─────────────┐                               │   │
│  │      │ 选择从站    │                               │   │
│  │      │ slave_id=N  │                               │   │
│  │      └──────┬──────┘                               │   │
│  │             │                                      │   │
│  │             ▼                                      │   │
│  │      ┌─────────────┐                               │   │
│  │      │ 发送读取命令 │                               │   │
│  │      │ 功能码0x03  │                               │   │
│  │      └──────┬──────┘                               │   │
│  │             │                                      │   │
│  │             ▼                                      │   │
│  │      ┌─────────────┐    失败    ┌─────────────┐   │   │
│  │      │ 等待响应    │───────────▶│ error_count++│   │   │
│  │      │            │            │ 继续下一个   │   │   │
│  │      └──────┬──────┘            └─────────────┘   │   │
│  │             │ 成功                                 │   │
│  │             ▼                                      │   │
│  │      ┌─────────────┐                               │   │
│  │      │ success_    │                               │   │
│  │      │ count++     │                               │   │
│  │      │ 写入data_   │                               │   │
│  │      │ model       │                               │   │
│  │      └─────────────┘                               │   │
│  │                                                     │   │
│  └─────────────────────────────────────────────────────┘   │
│                            │                                │
│                            ▼                                │
│         ┌──────────────────────────────────┐               │
│         │     串口设备 /dev/ttyUSB0         │               │
│         │  波特率9600, 8N1                  │               │
│         └──────────────────────────────────┘               │
│                            │                                │
│         ┌──────────────────┼──────────────────┐            │
│         ▼                  ▼                  ▼            │
│    ┌─────────┐       ┌─────────┐       ┌─────────┐        │
│    │ 从站#1  │       │ 从站#2  │       │ 从站#3  │        │
│    │ 地址=1  │       │ 地址=2  │       │ 地址=3  │        │
│    └─────────┘       └─────────┘       └─────────┘        │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

### 3.3 核心数据结构

```c
/* RTU从站设备信息 */
typedef struct {
    int slave_addr;          /* 从站地址 */
    int read_start_addr;     /* 读取起始寄存器地址 */
    int read_count;          /* 读取寄存器数量 */
    int error_count;         /* 累计错误数 */
    int success_count;       /* 累计成功数 */
} rtu_slave_t;
```

### 3.4 API接口说明

```c
/**
 * @brief 初始化 RTU 主站
 * @return EG_OK 成功
 * @note 读取串口配置，初始化libmodbus RTU上下文
 */
int modbus_rtu_master_init(void);

/**
 * @brief 启动 RTU 轮询线程
 * @return EG_OK 成功
 */
int modbus_rtu_master_start(void);

/**
 * @brief 停止 RTU 主站
 * @note 停止线程，关闭串口
 */
void modbus_rtu_master_stop(void);

/**
 * @brief 获取从站数量
 * @return 配置的从站数量
 */
int modbus_rtu_master_get_slave_count(void);

/**
 * @brief 向指定从站写入寄存器（用于TCP->RTU转发）
 * @param slave_addr 从站地址
 * @param start_addr 起始寄存器地址
 * @param count 写入数量
 * @param values 数据数组
 * @return EG_OK 成功
 */
int modbus_rtu_master_write_registers(int slave_addr, int start_addr, 
                                       int count, const uint16_t *values);
```

### 3.5 配置参数

在`gateway.ini`的`[modbus_rtu]`段配置：

| 参数 | 说明 | 默认值 | 可选值 |
|------|------|--------|--------|
| `device` | 串口设备 | /dev/ttyUSB0 | 有效设备路径 |
| `baudrate` | 波特率 | 9600 | 9600/19200/38400/115200 |
| `data_bits` | 数据位 | 8 | 7/8 |
| `parity` | 校验位 | N | N(无)/E(偶)/O(奇) |
| `stop_bits` | 停止位 | 1 | 1/2 |
| `slave_addresses` | 从站地址列表 | 1,2,3 | 逗号分隔，1-247 |
| `read_start_addr` | 读取起始地址 | 0 | 0-65535 |
| `read_count` | 读取数量 | 10 | 1-125 |
| `poll_interval_ms` | 轮询间隔 | 2000 | ≥100ms |
| `simulate` | 模拟模式 | true | true/false |

### 3.6 使用示例

```c
#include "modbus_rtu_master.h"
#include "logger.h"

void init_rtu_master(void) {
    int ret = modbus_rtu_master_init();
    if (ret != EG_OK) {
        LOG_W("Modbus RTU master init failed");
        return;
    }
    
    ret = modbus_rtu_master_start();
    if (ret != EG_OK) {
        LOG_E("Failed to start RTU master");
        return;
    }
    
    int slave_count = modbus_rtu_master_get_slave_count();
    LOG_I("RTU master started, polling %d slaves", slave_count);
}

void write_to_slave(void) {
    // 向从站#1写入数据
    uint16_t values[2] = {0x1234, 0x5678};
    int ret = modbus_rtu_master_write_registers(1, 0, 2, values);
    if (ret == EG_OK) {
        LOG_I("Write to slave #1 successful");
    }
}
```

### 3.7 数据映射

从站数据在data_model中的存储：

| data_model地址 | 存储内容 | 说明 |
|---------------|---------|------|
| 0x0100-0x0109 | 从站#1数据 | 10个寄存器 |
| 0x010A-0x0113 | 从站#2数据 | 10个寄存器 |
| 0x0114-0x011D | 从站#3数据 | 10个寄存器 |
| ... | ... | 依次类推 |

**计算公式**：从站N的数据起始地址 = `REG_ADDR_RTU_BASE` + (N-1) × `read_count`

### 3.8 注意事项

1. **串口权限**：确保运行用户有串口设备读写权限（添加到dialout组）
2. **地址范围**：从站地址必须在1-247范围内，0是广播地址
3. **轮询间隔**：根据从站数量和响应时间调整，避免超时
4. **模拟模式**：`simulate=true`时生成随机数据，无需真实硬件
5. **错误统计**：通过`error_count`和`success_count`监控通信质量

---

## 4. 协议转换引擎 (protocol_converter)

### 4.1 模块概述

协议转换引擎实现不同Modbus数据源之间的自动映射和转换，主要功能是将RTU从站数据映射到TCP服务端寄存器，实现TCP客户端对RTU设备的透明访问。

**核心功能**：
- RTU数据自动映射到TCP服务端
- TCP写入转发到RTU从站
- 转换统计信息记录
- 支持使能/禁用控制

### 4.2 架构设计

```
┌─────────────────────────────────────────────────────────────┐
│                 Protocol Converter Engine                    │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│  ┌─────────────────────────────────────────────────────┐   │
│  │              转换线程 (converter_thread)             │   │
│  ├─────────────────────────────────────────────────────┤   │
│  │                                                     │   │
│  │  场景1: RTU ──▶ TCP                                  │   │
│  │  ┌─────────────┐      ┌─────────────┐              │   │
│  │  │ 读取RTU数据  │─────▶│ 映射到TCP   │              │   │
│  │  │ 区域        │      │ 区域        │              │   │
│  │  │ 0x0100+     │      │ 0x0200+     │              │   │
│  │  └─────────────┘      └─────────────┘              │   │
│  │                                                     │   │
│  │  场景2: TCP ──▶ RTU                                  │   │
│  │  ┌─────────────┐      ┌─────────────┐              │   │
│  │  │ TCP写入    │─────▶│ 转发到RTU   │              │   │
│  │  │ 请求       │      │ 从站        │              │   │
│  │  │ (功能码0x10)│      │ (modbus_rtu │              │   │
│  │  │            │      │ _master_    │              │   │
│  │  │            │      │ write)      │              │   │
│  │  └─────────────┘      └─────────────┘              │   │
│  │                                                     │   │
│  │  统计更新:                                          │   │
│  │  • rtu_to_tcp_count++                              │   │
│  │  • tcp_to_rtu_count++                              │   │
│  │  • last_convert_time                               │   │
│  │                                                     │   │
│  └─────────────────────────────────────────────────────┘   │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

### 4.3 核心数据结构

```c
/* 转换统计信息 */
typedef struct {
    uint32_t rtu_to_tcp_count;    /* RTU->TCP 转换次数 */
    uint32_t tcp_to_rtu_count;    /* TCP->RTU 转换次数 */
    uint32_t error_count;         /* 错误次数 */
    time_t   last_convert_time;   /* 最后一次转换时间 */
} converter_stats_t;
```

### 4.4 API接口说明

```c
/**
 * @brief 初始化协议转换引擎
 * @return EG_OK 成功
 * @note 读取converter配置段
 */
int protocol_converter_init(void);

/**
 * @brief 启动转换线程
 * @return EG_OK 成功
 */
int protocol_converter_start(void);

/**
 * @brief 停止转换引擎
 */
void protocol_converter_stop(void);

/**
 * @brief 获取转换统计
 * @param stats 输出统计信息结构体
 */
void protocol_converter_get_stats(converter_stats_t *stats);
```

### 4.5 配置参数

在`gateway.ini`的`[converter]`段配置：

| 参数 | 说明 | 默认值 |
|------|------|--------|
| `enable` | 是否启用协议转换 | true |
| `rtu_base_addr` | RTU数据基地址 | 256 (0x0100) |
| `tcp_base_addr` | TCP映射目标基地址 | 512 (0x0200) |
| `reg_count` | 映射寄存器数量 | 256 |

### 4.6 转换规则

**RTU到TCP映射**：
```
RTU数据地址: 0x0100-0x01FF  ──映射──▶  TCP服务端地址: 0x0200-0x02FF
(从站#1数据)                              (SCADA可读取)
```

**TCP到RTU转发**：
```
SCADA写入 0x0200-0x0209  ──转发──▶  从站#1寄存器 0-9
SCADA写入 0x020A-0x0213  ──转发──▶  从站#2寄存器 0-9
```

### 4.7 使用示例

```c
#include "protocol_converter.h"
#include "logger.h"

void init_converter(void) {
    int ret = protocol_converter_init();
    if (ret != EG_OK) {
        LOG_W("Protocol converter init failed");
        return;
    }
    
    ret = protocol_converter_start();
    if (ret != EG_OK) {
        LOG_E("Failed to start protocol converter");
        return;
    }
    
    LOG_I("Protocol converter started");
}

void print_stats(void) {
    converter_stats_t stats;
    protocol_converter_get_stats(&stats);
    
    LOG_I("Converter stats:");
    LOG_I("  RTU->TCP: %u", stats.rtu_to_tcp_count);
    LOG_I("  TCP->RTU: %u", stats.tcp_to_rtu_count);
    LOG_I("  Errors: %u", stats.error_count);
    LOG_I("  Last convert: %s", ctime(&stats.last_convert_time));
}
```

### 4.8 注意事项

1. **依赖关系**：依赖`modbus_rtu_master`和`modbus_tcp_server`模块
2. **地址不冲突**：确保映射地址不与其他数据区域重叠
3. **写权限**：TCP到RTU转发需要RTU主站支持写操作
4. **性能影响**：频繁转换会增加CPU负载，根据需求调整

---

## 5. OPC UA服务端 (opcua_server)

### 5.1 模块概述

OPC UA（Open Platform Communications Unified Architecture）服务端提供符合工业标准的统一架构接口，使上位机系统可以通过OPC UA协议访问网关数据。

**核心功能**：
- OPC UA标准服务端实现
- 数据模型到OPC UA地址空间的映射
- 支持订阅/发布机制
- 安全连接支持（可选）

### 5.2 架构设计

```
┌─────────────────────────────────────────────────────────────┐
│                    OPC UA Server                             │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│   OPC UA客户端 ──TCP:4840──┐                                │
│   (如KEPServer)            │                                │
│                            ▼                                │
│                 ┌─────────────────────┐                     │
│                 │   OPC UA Server     │                     │
│                 │   (open62541)       │                     │
│                 └──────────┬──────────┘                     │
│                            │                                │
│                 ┌──────────┴──────────┐                     │
│                 │   地址空间映射       │                     │
│                 │                     │                     │
│                 │  Objects            │                     │
│                 │   └── Gateway       │                     │
│                 │        ├── Sensors  │                     │
│                 │        │    ├── Temp│                     │
│                 │        │    └── Humidity                  │
│                 │        ├── ModbusRTU                     │
│                 │        └── ModbusTCP                     │
│                 └──────────┬──────────┘                     │
│                            │                                │
│                            ▼                                │
│                 ┌─────────────────────┐                     │
│                 │   data_model        │                     │
│                 └─────────────────────┘                     │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

### 5.3 API接口说明

```c
/**
 * @brief 初始化 OPC UA 服务端
 * @return EG_OK 成功
 * @note 读取opcua配置段，创建open62541服务器
 */
int opcua_server_init(void);

/**
 * @brief 启动 OPC UA 服务端
 * @return EG_OK 成功
 */
int opcua_server_start(void);

/**
 * @brief 停止 OPC UA 服务端
 */
void opcua_server_stop(void);
```

### 5.4 配置参数

在`gateway.ini`的`[opcua]`段配置：

| 参数 | 说明 | 默认值 |
|------|------|--------|
| `enable` | 是否启用 | true |
| `port` | OPC UA端口 | 4840 |

### 5.5 使用示例

```c
#include "opcua_server.h"
#include "logger.h"

void init_opcua(void) {
    int ret = opcua_server_init();
    if (ret != EG_OK) {
        LOG_W("OPC UA server init failed");
        return;
    }
    
    ret = opcua_server_start();
    if (ret != EG_OK) {
        LOG_E("Failed to start OPC UA server");
        return;
    }
    
    LOG_I("OPC UA server started on port 4840");
}
```

### 5.6 注意事项

1. **依赖库**：需要安装open62541库，编译时自动检测
2. **端口冲突**：4840是标准OPC UA端口，确保未被占用
3. **地址空间**：自动从data_model生成对应的OPC UA节点
4. **安全模式**：默认启用匿名访问，生产环境建议配置证书认证
5. **编译条件**：未检测到open62541时自动禁用该功能

---

## 6. 协议模块关系图

```
┌─────────────────────────────────────────────────────────────┐
│                    协议模块整体架构                          │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│  ┌─────────────────────────────────────────────────────┐   │
│  │                    上位机/云端                        │   │
│  │  ┌─────────┐  ┌─────────┐  ┌─────────────────────┐  │   │
│  │  │ SCADA   │  │ MES     │  │ OPC UA客户端        │  │   │
│  │  │ (Modbus)│  │ (Modbus)│  │                     │  │   │
│  │  └────┬────┘  └────┬────┘  └──────────┬──────────┘  │   │
│  └───────┼────────────┼──────────────────┼─────────────┘   │
│          │            │                  │                 │
│          ▼            ▼                  ▼                 │
│  ┌─────────────────────────────────────────────────────┐   │
│  │              边缘网关协议层                          │   │
│  │                                                     │   │
│  │  ┌─────────────┐        ┌─────────────┐            │   │
│  │  │ Modbus TCP  │◄──────►│   data_     │            │   │
│  │  │ Server      │        │   model     │◄────────┐  │   │
│  │  │ (端口1502)  │        │   (数据中枢) │         │  │   │
│  │  └──────┬──────┘        └──────┬──────┘         │  │   │
│  │         │                      │                │  │   │
│  │         │              ┌───────┴───────┐        │  │   │
│  │         │              │               │        │  │   │
│  │         │              ▼               ▼        │  │   │
│  │         │        ┌──────────┐    ┌──────────┐   │  │   │
│  │         │        │ Modbus   │    │ Modbus   │   │  │   │
│  │         │        │ RTU      │    │ TCP      │   │  │   │
│  │         │        │ Master   │    │ Client   │   │  │   │
│  │         │        │ (串口)   │    │ (网口)   │   │  │   │
│  │         │        └────┬─────┘    └────┬─────┘   │  │   │
│  │         │             │               │         │  │   │
│  │         │             ▼               ▼         │  │   │
│  │         │        ┌──────────┐    ┌──────────┐   │  │   │
│  │         │        │ RTU从站  │    │ 远程PLC  │   │  │   │
│  │         │        │ #1,#2,#3 │    │          │   │  │   │
│  │         │        └──────────┘    └──────────┘   │  │   │
│  │         │                                       │  │   │
│  │         │        ┌──────────┐                   │  │   │
│  │         └───────►│ Protocol │◄──────────────────┘  │   │
│  │                  │ Converter│                      │   │
│  │                  │ (协议转换)│                      │   │
│  │                  └──────────┘                      │   │
│  │                                                     │   │
│  │  ┌─────────────┐        ┌─────────────┐            │   │
│  │  │ OPC UA      │◄──────►│ MQTT        │───────────►┘   │
│  │  │ Server      │        │ Client      │                │
│  │  │ (端口4840)  │        │ (上报云端)  │                │
│  │  └─────────────┘        └─────────────┘                │
│  │                                                     │   │
│  └─────────────────────────────────────────────────────┘   │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

---

## 7. 版本历史

| 版本 | 日期 | 修改内容 |
|------|------|---------|
| 1.0.0 | 2024-01 | 初始版本 |

---

**文档维护**：Industrial Edge Gateway Team  
**最后更新**：2024年

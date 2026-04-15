# 云端模块技术文档

## 目录
1. [MQTT客户端 (mqtt_client)](#1-mqtt客户端-mqttclient)

---

## 1. MQTT客户端 (mqtt_client)

### 1.1 模块概述

MQTT客户端模块实现MQTT协议客户端功能，负责将边缘网关采集的数据上报到云端MQTT Broker，同时订阅控制主题接收远程命令（如OTA升级、配置更新）。

**核心功能**：
- 与MQTT Broker建立持久连接
- 定时上报传感器和Modbus数据
- 订阅控制主题接收远程命令
- 自动重连机制
- QoS消息质量保证

### 1.2 架构设计

```
┌─────────────────────────────────────────────────────────────┐
│                    MQTT Client Architecture                  │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│  ┌─────────────────────────────────────────────────────┐   │
│  │              云端 MQTT Broker                        │   │
│  │  (如: mqtt.example.com:1883)                        │   │
│  │                                                     │   │
│  │  订阅: /edge/gateway/data  ◄─── 数据上报           │   │
│  │  发布: /edge/gateway/control ──► 命令下发          │   │
│  └────────────────────┬────────────────────────────────┘   │
│                       │                                     │
│                       │ TCP:1883                            │
│                       │                                     │
│  ┌────────────────────┴────────────────────────────────┐   │
│  │              MQTT Client (边缘网关)                  │   │
│  │                                                     │   │
│  │  ┌─────────────────────────────────────────────┐   │   │
│  │  │           连接管理线程                        │   │   │
│  │  │  • 建立/维护MQTT连接                         │   │   │
│  │  │  • 自动重连机制                              │   │   │
│  │  │  • 心跳保活 (KeepAlive)                      │   │   │
│  │  └─────────────────────────────────────────────┘   │   │
│  │                                                     │   │
│  │  ┌─────────────────────────────────────────────┐   │   │
│  │  │           发布线程 (publish_thread)          │   │   │
│  │  │                                             │   │   │
│  │  │  while (running) {                          │   │   │
│  │  │      1. 从data_model读取数据                 │   │   │
│  │  │      2. 构建JSON格式payload                  │   │   │
│  │  │      3. MQTTPublish() 上报                  │   │   │
│  │  │      4. sleep(interval_ms)                  │   │   │
│  │  │  }                                          │   │   │
│  │  └─────────────────────────────────────────────┘   │   │
│  │                                                     │   │
│  │  ┌─────────────────────────────────────────────┐   │   │
│  │  │           消息回调 (message_handler)         │   │   │
│  │  │                                             │   │   │
│  │  │  接收消息 ──▶ 解析JSON ──▶ 执行命令        │   │   │
│  │  │                              │              │   │   │
│  │  │                              ├── ota命令   │   │   │
│  │  │                              ├── config命令│   │   │
│  │  │                              └── 其他命令   │   │   │
│  │  └─────────────────────────────────────────────┘   │   │
│  │                                                     │   │
│  └─────────────────────────────────────────────────────┘   │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

### 1.3 核心数据结构

```c
/* MQTT客户端状态 */
typedef struct {
    MQTTClient client;           /* paho-mqtt客户端句柄 */
    pthread_t publish_thread;    /* 发布线程 */
    volatile int running;        /* 运行标志 */
    volatile int connected;      /* 连接状态 */
    
    /* 配置参数 */
    bool enable;                 /* 是否启用 */
    char broker_host[64];        /* Broker地址 */
    int broker_port;             /* Broker端口 */
    char client_id[32];          /* 客户端ID */
    char username[32];           /* 认证用户名 */
    char password[32];           /* 认证密码 */
    char pub_topic[64];          /* 发布主题 */
    char sub_topic[64];          /* 订阅主题 */
    int interval_ms;             /* 上报间隔 */
} mqtt_client_t;
```

### 1.4 数据上报格式

#### 上行数据（网关→云端）

```json
{
    "device_id": "edge_gateway_001",
    "timestamp": 1705312800000,
    "version": "1.0.0",
    "sensors": {
        "temperature": 25.5,
        "humidity": 60.0,
        "pressure": 101.3
    },
    "modbus_rtu": {
        "slave_1": [0, 1, 2, 3, 4, 5, 6, 7, 8, 9],
        "slave_2": [10, 11, 12, 13, 14, 15, 16, 17, 18, 19],
        "slave_3": [20, 21, 22, 23, 24, 25, 26, 27, 28, 29]
    },
    "modbus_tcp_client": [100, 101, 102, 103, 104, 105, 106, 107, 108, 109],
    "system": {
        "uptime": 3600,
        "memory_usage": 45.2,
        "cpu_usage": 12.5
    }
}
```

**字段说明**：

| 字段 | 类型 | 说明 |
|------|------|------|
| `device_id` | string | 设备唯一标识 |
| `timestamp` | int64 | 时间戳（毫秒） |
| `version` | string | 固件版本 |
| `sensors` | object | 传感器数据 |
| `modbus_rtu` | object | RTU从站数据 |
| `modbus_tcp_client` | array | TCP客户端读取的数据 |
| `system` | object | 系统状态信息 |

#### 下行命令（云端→网关）

**OTA升级命令**：
```json
{
    "cmd": "ota",
    "url": "http://update.example.com/firmware/v1.1.0.bin",
    "md5": "d41d8cd98f00b204e9800998ecf8427e",
    "version": "1.1.0"
}
```

**配置更新命令**：
```json
{
    "cmd": "config",
    "section": "sensor",
    "key": "poll_interval_ms",
    "value": "2000"
}
```

**重启命令**：
```json
{
    "cmd": "reboot"
}
```

### 1.5 API接口说明

#### 初始化与控制

```c
/**
 * @brief 初始化MQTT客户端
 * @return EG_OK 成功，EG_ERR_GENERAL 失败
 * @note 读取gateway.ini中[mqtt]段配置
 */
int mqtt_client_init(void);

/**
 * @brief 启动MQTT线程（定时上报+订阅下行）
 * @return EG_OK 成功
 * @note 创建连接和发布线程
 */
int mqtt_client_start(void);

/**
 * @brief 停止MQTT客户端
 * @note 断开连接，停止线程，释放资源
 */
void mqtt_client_stop(void);
```

#### 状态查询与手动操作

```c
/**
 * @brief 获取连接状态
 * @return true 已连接，false 未连接
 */
bool mqtt_client_is_connected(void);

/**
 * @brief 手动发布一条消息
 * @param topic 主题名称
 * @param payload 消息内容（JSON格式）
 * @return EG_OK 成功，其他错误码失败
 * @note 可用于告警等即时消息推送
 */
int mqtt_client_publish(const char *topic, const char *payload);
```

### 1.6 配置参数

在`gateway.ini`的`[mqtt]`段配置：

| 参数 | 说明 | 默认值 | 示例 |
|------|------|--------|------|
| `enable` | 是否启用MQTT | true | true/false |
| `broker_host` | MQTT服务器地址 | localhost | mqtt.example.com |
| `broker_port` | MQTT端口 | 1883 | 1883/8883(TLS) |
| `client_id` | 客户端标识 | edge_gateway_001 | 需全局唯一 |
| `username` | 认证用户名 | （空） | gateway_user |
| `password` | 认证密码 | （空） | secret123 |
| `pub_topic` | 数据上报主题 | /edge/gateway/data | /factory/line1/data |
| `sub_topic` | 命令订阅主题 | /edge/gateway/control | /factory/line1/cmd |
| `interval_ms` | 上报间隔（毫秒） | 5000 | 1000-60000 |

### 1.7 使用示例

#### 示例1：基础使用

```c
#include "mqtt_client.h"
#include "logger.h"

void init_mqtt(void) {
    // 初始化
    int ret = mqtt_client_init();
    if (ret != EG_OK) {
        LOG_E("MQTT client init failed");
        return;
    }
    
    // 启动
    ret = mqtt_client_start();
    if (ret != EG_OK) {
        LOG_E("Failed to start MQTT client");
        return;
    }
    
    LOG_I("MQTT client started");
}

void check_mqtt_status(void) {
    if (mqtt_client_is_connected()) {
        LOG_I("MQTT connected to broker");
    } else {
        LOG_W("MQTT not connected");
    }
}

void cleanup_mqtt(void) {
    mqtt_client_stop();
    LOG_I("MQTT client stopped");
}
```

#### 示例2：手动发布告警

```c
void send_alarm(const char *alarm_type, const char *message) {
    char payload[256];
    
    snprintf(payload, sizeof(payload),
        "{"
        "\"alarm_type\":\"%s\","
        "\"message\":\"%s\","
        "\"timestamp\":%llu,"
        "\"severity\":\"high\""
        "}",
        alarm_type, message, get_timestamp_ms());
    
    int ret = mqtt_client_publish("/edge/gateway/alarm", payload);
    if (ret == EG_OK) {
        LOG_I("Alarm sent: %s", alarm_type);
    } else {
        LOG_E("Failed to send alarm");
    }
}

// 使用示例
void on_temperature_high(float temp) {
    char msg[128];
    snprintf(msg, sizeof(msg), "Temperature too high: %.1f°C", temp);
    send_alarm("TEMP_HIGH", msg);
}
```

#### 示例3：配置示例

```ini
[mqtt]
enable = true
broker_host = mqtt.example.com
broker_port = 1883
client_id = factory_line1_gateway
username = gateway_user
password = your_password_here
pub_topic = /factory/line1/sensor/data
sub_topic = /factory/line1/gateway/cmd
interval_ms = 10000
```

### 1.8 自动重连机制

```
连接状态图:

    ┌─────────────┐
    │   初始化    │
    └──────┬──────┘
           │
           ▼
    ┌─────────────┐     连接失败      ┌─────────────┐
    │  尝试连接   │──────────────────▶│  等待重连   │
    └──────┬──────┘                   └──────┬──────┘
           │ 连接成功                        │
           ▼                                │ 5秒后重试
    ┌─────────────┐◄────────────────────────┘
    │   已连接    │
    └──────┬──────┘
           │
           ├── 正常上报 ──▶ 保持连接
           │
           ├── 连接断开 ──▶ 进入等待重连
           │
           └── 收到断开 ──▶ 进入等待重连
```

**重连策略**：
- 连接失败后等待5秒重试
- 持续尝试直到成功
- 指数退避（可选）

### 1.9 QoS级别

| QoS | 名称 | 说明 | 使用场景 |
|-----|------|------|---------|
| 0 | 最多一次 | 不保证送达 | 高频数据，允许丢失 |
| 1 | 至少一次 | 保证送达，可能重复 | 默认级别，命令下发 |
| 2 | 恰好一次 | 保证送达且不重复 | 关键数据，支付等 |

**本项目默认使用QoS 1**，平衡可靠性和性能。

### 1.10 注意事项

1. **网络稳定性**：确保网关到Broker的网络稳定
2. **认证安全**：生产环境使用TLS加密（端口8883）
3. **Client ID唯一**：同一Broker上Client ID必须唯一
4. **消息大小**：注意Broker对消息大小的限制（通常64KB-256MB）
5. **遗嘱消息**：建议设置遗嘱消息，网关异常断开时通知云端
6. **心跳间隔**：保持合适的KeepAlive间隔（通常60秒）
7. **线程安全**：mqtt_client_publish()是线程安全的

### 1.11 性能指标

| 指标 | 数值 | 说明 |
|------|------|------|
| 上报频率 | 可配置 | 默认5秒 |
| 连接延迟 | <1s | 到Broker的连接时间 |
| 消息大小 | ~1KB | 典型数据包大小 |
| 重连时间 | 5s | 失败后重试间隔 |
| 并发能力 | 单连接 | MQTT协议限制 |

### 1.12 故障排查

| 现象 | 可能原因 | 解决方案 |
|------|---------|---------|
| 无法连接 | Broker地址错误 | 检查broker_host和端口 |
| 认证失败 | 用户名/密码错误 | 核对认证信息 |
| 频繁断开 | 网络不稳定 | 检查网络，考虑QoS 1 |
| 消息丢失 | QoS 0使用 | 改用QoS 1 |
| Client ID冲突 | ID已被使用 | 更换唯一的Client ID |

---

## 2. MQTT与系统其他模块的关系

```
┌─────────────────────────────────────────────────────────────┐
│              MQTT与其他模块的交互关系                         │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│  ┌─────────────┐                                            │
│  │ 云端平台    │                                            │
│  │ MQTT Broker │                                            │
│  └──────┬──────┘                                            │
│         │ MQTT协议                                          │
│         ▼                                                   │
│  ┌─────────────┐        读取数据      ┌─────────────┐       │
│  │ mqtt_client │◄────────────────────│ data_model  │       │
│  │             │                     │ (传感器/    │       │
│  │             │                     │  Modbus数据)│       │
│  └──────┬──────┘                     └─────────────┘       │
│         │                                                   │
│         │ 命令下发                                          │
│         ▼                                                   │
│  ┌─────────────────────────────────────────────┐           │
│  │              命令分发器                      │           │
│  ├─────────────────────────────────────────────┤           │
│  │                                             │           │
│  │  ┌─────────┐  ┌─────────┐  ┌─────────┐    │           │
│  │  │ ota_    │  │ config_ │  │ system_ │    │           │
│  │  │ manager │  │ manager │  │ reboot  │    │           │
│  │  │ (升级)  │  │ (配置)  │  │ (重启)  │    │           │
│  │  └─────────┘  └─────────┘  └─────────┘    │           │
│  │                                             │           │
│  └─────────────────────────────────────────────┘           │
│                                                             │
│  数据流向：                                                  │
│  传感器 ──▶ data_model ──▶ mqtt_client ──▶ 云端            │
│                                                             │
│  命令流向：                                                  │
│  云端 ──▶ mqtt_client ──▶ 命令处理 ──▶ 各模块              │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

---

## 3. 版本历史

| 版本 | 日期 | 修改内容 |
|------|------|---------|
| 1.0.0 | 2024-01 | 初始版本，基础MQTT功能 |

---

**文档维护**：Industrial Edge Gateway Team  
**最后更新**：2024年

# 核心模块技术文档

## 目录
1. [数据模型模块 (data_model)](#1-数据模型模块-datamodel)
2. [配置管理模块 (config_manager)](#2-配置管理模块-configmanager)
3. [日志系统模块 (logger)](#3-日志系统模块-logger)

---

## 1. 数据模型模块 (data_model)

### 1.1 模块概述

数据模型模块是整个边缘网关的**数据中枢**，提供统一的Modbus寄存器模型，实现所有模块间的数据交换。采用单例模式管理全局数据，使用读写锁保证线程安全。

**设计目标**：
- 统一数据存储格式，简化模块间通信
- 线程安全，支持高并发访问
- 符合Modbus协议标准，便于工业系统集成

### 1.2 架构设计

```
┌─────────────────────────────────────────────────────────┐
│                    数据模型层                            │
├─────────────┬─────────────┬─────────────┬───────────────┤
│ 保持寄存器   │ 输入寄存器   │ 线圈        │ 离散输入      │
│ Holding Reg │ Input Reg   │ Coils       │ Discrete In   │
│ [1024]      │ [1024]      │ [256]       │ [256]         │
│ 可读可写     │ 只读        │ 可读可写     │ 只读          │
└──────┬──────┴──────┬──────┴──────┬──────┴───────┬───────┘
       │             │             │              │
   读写锁        读写锁         读写锁          读写锁
```

### 1.3 数据结构

```c
typedef struct {
    uint16_t holding_registers[REG_HOLDING_COUNT];   /* 保持寄存器 1024个 */
    uint16_t input_registers[REG_INPUT_COUNT];       /* 输入寄存器 1024个 */
    uint8_t  coils[REG_COIL_COUNT];                  /* 线圈 256个 */
    uint8_t  discrete_inputs[REG_DISCRETE_COUNT];    /* 离散输入 256个 */
    pthread_rwlock_t holding_lock;                   /* 保持寄存器锁 */
    pthread_rwlock_t input_lock;                     /* 输入寄存器锁 */
    pthread_rwlock_t coil_lock;                      /* 线圈锁 */
    pthread_rwlock_t discrete_lock;                  /* 离散输入锁 */
} data_model_t;
```

### 1.4 寄存器地址映射

| 地址范围 | 用途 | 说明 |
|---------|------|------|
| 0x0000 - 0x000F | 温湿度传感器 | 温度、湿度数据存储 |
| 0x0010 - 0x001F | 压力传感器 | 压力值存储 |
| 0x0100 - 0x01FF | RTU从站数据 | Modbus RTU主站读取的数据 |
| 0x0200 - 0x02FF | TCP客户端数据 | Modbus TCP客户端读取的数据 |
| 0x0300 - 0x03FF | 预留扩展 | 保留供未来使用 |

### 1.5 API接口说明

#### 初始化与销毁

```c
/**
 * @brief 初始化数据模型
 * @return EG_OK(0) 成功，其他错误码失败
 * @note 必须在其他模块之前初始化
 */
int data_model_init(void);

/**
 * @brief 销毁数据模型，释放资源
 */
void data_model_destroy(void);

/**
 * @brief 获取数据模型实例（单例）
 * @return 数据模型指针，未初始化返回NULL
 */
data_model_t *data_model_get_instance(void);
```

#### 保持寄存器操作

```c
/**
 * @brief 读取保持寄存器
 * @param addr 起始地址 (0 - REG_HOLDING_COUNT-1)
 * @param count 读取数量
 * @param dest 目标缓冲区（调用者分配）
 * @return EG_OK 成功，EG_ERR_INVALID_PARAM 参数错误，EG_ERR_NOT_INIT 未初始化
 */
int data_model_read_holding_registers(uint16_t addr, uint16_t count, uint16_t *dest);

/**
 * @brief 写入保持寄存器
 * @param addr 起始地址
 * @param count 写入数量
 * @param src 数据源缓冲区
 * @return EG_OK 成功，其他错误码失败
 */
int data_model_write_holding_registers(uint16_t addr, uint16_t count, const uint16_t *src);

/**
 * @brief 写入单个保持寄存器（便捷函数）
 * @param addr 寄存器地址
 * @param value 要写入的值
 * @return EG_OK 成功
 */
int data_model_write_holding_register(uint16_t addr, uint16_t value);

/**
 * @brief 读取单个保持寄存器（便捷函数）
 * @param addr 寄存器地址
 * @param value 输出参数，读取的值
 * @return EG_OK 成功
 */
int data_model_read_holding_register(uint16_t addr, uint16_t *value);
```

#### 输入寄存器操作

```c
int data_model_read_input_registers(uint16_t addr, uint16_t count, uint16_t *dest);
int data_model_write_input_registers(uint16_t addr, uint16_t count, const uint16_t *src);
int data_model_write_input_register(uint16_t addr, uint16_t value);
```

#### 线圈操作

```c
int data_model_read_coils(uint16_t addr, uint16_t count, uint8_t *dest);
int data_model_write_coils(uint16_t addr, uint16_t count, const uint8_t *src);
```

#### 离散输入操作

```c
int data_model_read_discrete_inputs(uint16_t addr, uint16_t count, uint8_t *dest);
int data_model_write_discrete_inputs(uint16_t addr, uint16_t count, const uint8_t *src);
```

#### 调试功能

```c
/**
 * @brief 打印寄存器值（调试用）
 * @param addr 起始地址
 * @param count 打印数量
 */
void data_model_dump_registers(uint16_t addr, uint16_t count);
```

### 1.6 使用示例

#### 示例1：传感器数据写入

```c
#include "data_model.h"
#include "common.h"

void store_sensor_data(float temperature, float humidity) {
    // 将浮点温度转换为整数存储（放大100倍保留2位小数）
    uint16_t temp_int = (uint16_t)(temperature * 100);
    uint16_t humid_int = (uint16_t)(humidity * 100);
    
    // 写入保持寄存器
    data_model_write_holding_register(REG_ADDR_TEMP_HUMIDITY_BASE, temp_int);
    data_model_write_holding_register(REG_ADDR_TEMP_HUMIDITY_BASE + 1, humid_int);
    
    LOG_D("Sensor data stored: temp=%.2f, humidity=%.2f", temperature, humidity);
}
```

#### 示例2：批量数据读取

```c
void read_rtu_data(void) {
    uint16_t rtu_data[10];
    int ret;
    
    // 从RTU数据区域读取10个寄存器
    ret = data_model_read_holding_registers(REG_ADDR_RTU_BASE, 10, rtu_data);
    if (ret != EG_OK) {
        LOG_E("Failed to read RTU data");
        return;
    }
    
    // 处理数据...
    for (int i = 0; i < 10; i++) {
        printf("RTU[%d] = %d\n", i, rtu_data[i]);
    }
}
```

#### 示例3：线圈控制

```c
void control_relay(uint8_t relay_id, uint8_t state) {
    uint8_t coil_value = state ? 1 : 0;
    
    // 写入线圈状态
    data_model_write_coils(relay_id, 1, &coil_value);
    
    LOG_I("Relay %d set to %s", relay_id, state ? "ON" : "OFF");
}
```

### 1.7 线程安全说明

数据模型使用**读写锁（pthread_rwlock）**保证线程安全：

- **读操作**：多个线程可同时读取
- **写操作**：独占访问，阻塞其他读写
- **锁粒度**：每种寄存器类型独立加锁，减少竞争

**最佳实践**：
1. 批量操作时尽量一次性读写多个寄存器，减少锁切换
2. 避免在持有锁时执行耗时操作
3. 始终检查返回值，处理错误情况

### 1.8 注意事项

1. **初始化顺序**：必须在所有使用数据模型的模块之前调用`data_model_init()`
2. **地址范围**：所有API内部进行地址越界检查，超出范围返回`EG_ERR_INVALID_PARAM`
3. **空指针检查**：dest/src参数为NULL时返回错误
4. **单例模式**：不要直接访问`g_data_model`，始终通过API访问
5. **数据持久化**：数据模型存储在内存中，重启后数据丢失

### 1.9 性能指标

| 指标 | 数值 | 说明 |
|------|------|------|
| 寄存器容量 | 1024+1024+256+256 | 保持+输入+线圈+离散 |
| 单次最大读写 | 256个寄存器 | 受API参数限制 |
| 锁竞争 | 低 | 四类寄存器独立加锁 |
| 内存占用 | ~4.5KB | 不含锁结构 |

---

## 2. 配置管理模块 (config_manager)

### 2.1 模块概述

配置管理模块提供INI格式配置文件的解析、查询和热加载功能。支持通过Linux inotify机制监控文件变更，实现配置动态更新而无需重启服务。

**核心特性**：
- INI格式配置文件解析
- 支持字符串、整数、浮点、布尔类型
- 配置文件热加载（inotify监控）
- 变更回调通知机制

### 2.2 配置文件格式

```ini
; 注释以分号开头
[section_name]           ; 配置段
key1 = value1            ; 字符串值
key2 = 123               ; 整数值
key3 = 3.14              ; 浮点值
key4 = true              ; 布尔值

[another_section]
host = localhost
port = 8080
enable = yes
```

### 2.3 数据结构

```c
/* 配置项结构 */
typedef struct {
    char section[CONFIG_MAX_SECTION_LEN];  /* 段名，最大64字符 */
    char key[CONFIG_MAX_KEY_LEN];          /* 键名，最大64字符 */
    char value[CONFIG_MAX_VALUE_LEN];      /* 值，最大256字符 */
} config_item_t;

/* 配置变更回调函数类型 */
typedef void (*config_change_callback_t)(
    const char *section, 
    const char *key,
    const char *value, 
    void *user_data
);
```

### 2.4 限制说明

| 限制项 | 数值 | 说明 |
|--------|------|------|
| 最大配置项 | 256个 | 可编译时调整 |
| 最大回调数 | 8个 | 模块注册上限 |
| Section长度 | 64字符 | 含终止符 |
| Key长度 | 64字符 | 含终止符 |
| Value长度 | 256字符 | 含终止符 |
| 文件路径 | 256字符 | 含终止符 |

### 2.5 API接口说明

#### 初始化与销毁

```c
/**
 * @brief 初始化配置管理器，加载INI文件
 * @param config_file 配置文件路径（相对或绝对）
 * @return 0 成功，-1 失败
 * @note 必须先于其他模块初始化
 */
int config_init(const char *config_file);

/**
 * @brief 销毁配置管理器，释放资源
 */
void config_destroy(void);
```

#### 配置读取

```c
/**
 * @brief 获取字符串配置值
 * @param section 配置段名
 * @param key 配置键名
 * @param default_val 默认值（未找到时返回）
 * @return 配置值字符串指针，或default_val
 * @note 返回的是内部缓冲区，不要释放
 */
const char *config_get_string(const char *section, const char *key, 
                               const char *default_val);

/**
 * @brief 获取整数配置值
 * @param section 配置段名
 * @param key 配置键名
 * @param default_val 默认值
 * @return 整数值，解析失败返回default_val
 */
int config_get_int(const char *section, const char *key, int default_val);

/**
 * @brief 获取浮点配置值
 * @param section 配置段名
 * @param key 配置键名
 * @param default_val 默认值
 * @return 浮点值，解析失败返回default_val
 */
double config_get_float(const char *section, const char *key, double default_val);

/**
 * @brief 获取布尔配置值
 * @param section 配置段名
 * @param key 配置键名
 * @param default_val 默认值
 * @return 布尔值
 * @note 支持：true/false, yes/no, 1/0（不区分大小写）
 */
bool config_get_bool(const char *section, const char *key, bool default_val);
```

#### 热加载功能

```c
/**
 * @brief 重新加载配置文件
 * @return 0 成功，-1 失败
 * @note 对比变更项并触发已注册的回调函数
 */
int config_reload(void);

/**
 * @brief 注册配置变更回调函数
 * @param callback 回调函数指针
 * @param user_data 用户数据，传递给回调函数
 * @return 0 成功，-1 失败（回调数组已满）
 * @note 回调在配置变更时触发
 */
int config_register_callback(config_change_callback_t callback, void *user_data);

/**
 * @brief 启动配置文件监控线程（inotify热加载）
 * @return 0 成功，-1 失败
 * @note 使用Linux inotify API监控文件变更
 */
int config_start_watch(void);

/**
 * @brief 停止配置文件监控
 */
void config_stop_watch(void);
```

### 2.6 使用示例

#### 示例1：基础配置读取

```c
#include "config_manager.h"

void load_config(void) {
    // 初始化配置
    if (config_init("./config/gateway.ini") != 0) {
        fprintf(stderr, "Failed to load config\n");
        return;
    }
    
    // 读取各类配置
    const char *host = config_get_string("mqtt", "broker_host", "localhost");
    int port = config_get_int("mqtt", "broker_port", 1883);
    bool enable = config_get_bool("mqtt", "enable", false);
    double threshold = config_get_float("sensor", "alarm_threshold", 50.0);
    
    printf("MQTT: %s:%d (enable=%s)\n", host, port, enable ? "yes" : "no");
}
```

#### 示例2：配置变更回调

```c
#include "config_manager.h"
#include "logger.h"

/* MQTT模块配置变更处理 */
void mqtt_on_config_change(const char *section, const char *key, 
                           const char *value, void *user_data) {
    if (strcmp(section, "mqtt") != 0) {
        return;  // 只处理mqtt段的变更
    }
    
    LOG_I("MQTT config changed: %s = %s", key, value);
    
    if (strcmp(key, "broker_host") == 0) {
        // 重新连接MQTT服务器
        mqtt_reconnect(value);
    } else if (strcmp(key, "interval_ms") == 0) {
        // 更新上报间隔
        int interval = atoi(value);
        mqtt_set_interval(interval);
    }
}

void init_mqtt_config(void) {
    // 注册配置变更回调
    config_register_callback(mqtt_on_config_change, NULL);
    
    // 启动配置热监控
    config_start_watch();
}
```

#### 示例3：手动重载配置

```c
void reload_config_command(void) {
    LOG_I("Reloading configuration...");
    
    if (config_reload() == 0) {
        LOG_I("Configuration reloaded successfully");
    } else {
        LOG_E("Failed to reload configuration");
    }
}
```

### 2.7 配置热加载机制

```
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│  用户编辑    │────▶│  inotify    │────▶│  监控线程    │
│ gateway.ini │     │  文件事件   │     │  检测变更   │
└─────────────┘     └─────────────┘     └──────┬──────┘
                                               │
                                               ▼
                                        ┌─────────────┐
                                        │ config_reload│
                                        │  重新解析    │
                                        └──────┬──────┘
                                               │
                                               ▼
                                        ┌─────────────┐
                                        │ 对比新旧值   │
                                        │ 触发回调     │
                                        └─────────────┘
```

### 2.8 注意事项

1. **回调触发条件**：仅当配置值**实际变更**时才触发回调，相同值重写不会触发
2. **线程安全**：配置读取是线程安全的，但配置重载期间可能有短暂不一致
3. **内存管理**：返回的字符串是内部缓冲区指针，不应被调用者释放或修改
4. **路径处理**：建议使用绝对路径，避免工作目录变化导致找不到文件
5. **错误处理**：配置项不存在时返回默认值，不会报错
6. **并发重载**：避免在回调函数中调用`config_reload()`，防止递归

### 2.9 配置示例文件

```ini
# ============================================
# Industrial Edge Gateway Configuration
# ============================================

[general]
log_level = debug
log_file = /var/log/edge-gateway.log
daemon = false

[sensor]
poll_interval_ms = 1000
simulate = true
i2c_device = /dev/i2c-1
spi_device = /dev/spidev0.0

[modbus_tcp]
ip = 0.0.0.0
port = 1502
max_connections = 5

[modbus_rtu]
device = /dev/ttyUSB0
baudrate = 9600
parity = N
stop_bits = 1
slave_addresses = 1,2,3
poll_interval_ms = 2000
simulate = true

[mqtt]
broker_host = localhost
broker_port = 1883
client_id = edge_gateway_001
username = 
password = 
pub_topic = /edge/gateway/data
sub_topic = /edge/gateway/control
interval_ms = 5000
enable = true
```

---

## 3. 日志系统模块 (logger)

### 3.1 模块概述

日志系统提供线程安全的日志记录功能，支持多级别日志输出到终端和文件。所有模块通过统一的宏接口记录日志，便于问题排查和系统监控。

**核心特性**：
- 五级日志级别（DEBUG/INFO/WARN/ERROR/NONE）
- 线程安全（互斥锁保护）
- 支持文件输出和终端输出
- 自动包含文件名和行号
- 运行时动态调整日志级别

### 3.2 日志级别

| 级别 | 枚举值 | 用途 | 生产环境建议 |
|------|--------|------|-------------|
| DEBUG | 0 | 调试信息，详细执行流程 | 关闭 |
| INFO | 1 | 正常运行信息 | 开启 |
| WARN | 2 | 警告信息，非致命异常 | 开启 |
| ERROR | 3 | 错误信息，需要处理 | 开启 |
| NONE | 4 | 关闭所有日志 | - |

**级别控制规则**：只输出**大于等于**当前级别的日志。例如设置为INFO时，DEBUG日志被过滤。

### 3.3 API接口说明

#### 初始化与销毁

```c
/**
 * @brief 初始化日志系统
 * @param level 日志级别，低于此级别的日志将被忽略
 * @param log_file 日志文件路径，为NULL则只输出到stderr
 * @return 0 成功，-1 失败
 * @note 建议在config_manager之后初始化
 */
int logger_init(log_level_t level, const char *log_file);

/**
 * @brief 关闭日志系统，释放资源
 * @note 会刷新缓冲区并关闭文件
 */
void logger_destroy(void);
```

#### 级别控制

```c
/**
 * @brief 设置日志级别
 * @param level 新的日志级别
 * @note 可运行时动态调整
 */
void logger_set_level(log_level_t level);

/**
 * @brief 获取当前日志级别
 * @return 当前日志级别
 */
log_level_t logger_get_level(void);
```

#### 日志记录

```c
/**
 * @brief 核心日志函数（通常通过宏调用）
 * @param level 日志级别
 * @param file 源文件名（自动填充）
 * @param line 行号（自动填充）
 * @param fmt 格式化字符串（printf风格）
 * @param ... 可变参数
 */
void logger_log(log_level_t level, const char *file, int line, 
                const char *fmt, ...);
```

#### 便捷宏

```c
#define LOG_D(fmt, ...) logger_log(LOG_LEVEL_DEBUG, __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define LOG_I(fmt, ...) logger_log(LOG_LEVEL_INFO,  __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define LOG_W(fmt, ...) logger_log(LOG_LEVEL_WARN,  __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define LOG_E(fmt, ...) logger_log(LOG_LEVEL_ERROR, __FILE__, __LINE__, fmt, ##__VA_ARGS__)
```

### 3.4 使用示例

#### 示例1：基础使用

```c
#include "logger.h"

void example_function(void) {
    LOG_D("Entering example_function");  // DEBUG级别
    
    int result = do_something();
    LOG_I("Operation completed, result=%d", result);  // INFO级别
    
    if (result < 0) {
        LOG_W("Unexpected result: %d", result);  // WARN级别
    }
    
    if (result == -1) {
        LOG_E("Critical error occurred");  // ERROR级别
        return;
    }
    
    LOG_D("Leaving example_function");
}
```

#### 示例2：初始化配置

```c
#include "config_manager.h"
#include "logger.h"

void init_logging(void) {
    // 从配置读取日志设置
    const char *level_str = config_get_string("general", "log_level", "info");
    const char *log_file = config_get_string("general", "log_file", NULL);
    
    log_level_t level = LOG_LEVEL_INFO;
    if (strcmp(level_str, "debug") == 0) level = LOG_LEVEL_DEBUG;
    else if (strcmp(level_str, "info") == 0) level = LOG_LEVEL_INFO;
    else if (strcmp(level_str, "warn") == 0) level = LOG_LEVEL_WARN;
    else if (strcmp(level_str, "error") == 0) level = LOG_LEVEL_ERROR;
    
    // 空字符串视为NULL
    if (log_file && strlen(log_file) == 0) {
        log_file = NULL;
    }
    
    // 初始化日志
    logger_init(level, log_file);
    
    LOG_I("Logger initialized, level=%s, file=%s", 
          level_str, log_file ? log_file : "stderr");
}
```

#### 示例3：动态调整级别

```c
void set_debug_mode(bool enable) {
    if (enable) {
        logger_set_level(LOG_LEVEL_DEBUG);
        LOG_I("Debug mode enabled");
    } else {
        logger_set_level(LOG_LEVEL_INFO);
        LOG_I("Debug mode disabled");
    }
}
```

### 3.5 日志输出格式

```
[2024-01-15 10:30:45] [INFO] [main.c:42] Gateway started successfully
[2024-01-15 10:30:45] [DEBUG] [modbus_tcp_client.c:156] Connected to 192.168.1.100:502
[2024-01-15 10:30:46] [WARN] [sensor_driver.c:89] Sensor read timeout, retrying...
[2024-01-15 10:30:47] [ERROR] [mqtt_client.c:203] Failed to connect to broker: Connection refused
```

格式说明：`[时间戳] [级别] [文件名:行号] 消息内容`

### 3.6 注意事项

1. **初始化顺序**：建议在`config_manager`初始化之后调用`logger_init()`
2. **线程安全**：日志记录是线程安全的，但初始化/销毁应在单线程环境执行
3. **性能影响**：DEBUG日志在生产环境应关闭，避免频繁IO影响性能
4. **文件大小**：目前无自动轮转功能，长期运行需外部日志轮转工具（如logrotate）
5. **缓冲区**：日志立即写入文件（无缓冲），确保崩溃时日志不丢失
6. **宏的使用**：始终使用LOG_D/I/W/E宏，不要直接调用logger_log()

### 3.7 性能指标

| 指标 | 数值 | 说明 |
|------|------|------|
| 线程安全 | 是 | 互斥锁保护 |
| 日志延迟 | <1ms | 单条日志写入 |
| 格式化开销 | 低 | printf风格格式化 |
| 内存占用 | 低 | 无缓冲区，直接写入 |

---

## 4. 核心模块关系图

```
┌─────────────────────────────────────────────────────────────┐
│                        核心模块关系                          │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│  ┌─────────────┐      ┌─────────────┐      ┌─────────────┐  │
│  │   logger    │◄────►│ config_mgr  │◄────►│ data_model  │  │
│  │   (日志)     │      │  (配置管理)  │      │  (数据模型)  │  │
│  └──────┬──────┘      └──────┬──────┘      └──────┬──────┘  │
│         │                    │                    │         │
│         └────────────────────┴────────────────────┘         │
│                              │                              │
│                              ▼                              │
│                    ┌─────────────────┐                      │
│                    │   功能模块层     │                      │
│                    │ (protocol/cloud │                      │
│                    │  /driver/ota/web)│                      │
│                    └─────────────────┘                      │
│                                                             │
│  依赖关系：                                                  │
│  • logger 依赖 config_mgr（从配置读取日志级别）               │
│  • 所有模块依赖 logger（记录日志）                           │
│  • 所有模块依赖 config_mgr（读取配置）                       │
│  • 所有模块依赖 data_model（数据交换）                       │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

---

## 5. 版本历史

| 版本 | 日期 | 修改内容 |
|------|------|---------|
| 1.0.0 | 2024-01 | 初始版本，基础功能实现 |

---

**文档维护**：Industrial Edge Gateway Team  
**最后更新**：2024年

# 驱动模块技术文档

## 目录
1. [传感器驱动框架 (sensor_driver)](#1-传感器驱动框架-sensordriver)
2. [I2C驱动 (i2c_driver)](#2-i2c驱动-i2cdriver)
3. [SPI驱动 (spi_driver)](#3-spi驱动-spidriver)

---

## 1. 传感器驱动框架 (sensor_driver)

### 1.1 模块概述

传感器驱动框架提供统一的硬件抽象层，支持多种传感器类型和通信接口。采用驱动注册机制，便于扩展新传感器类型，实现硬件无关的采集逻辑。

**核心特性**：
- 统一的驱动接口定义
- 多驱动注册管理（最多8个）
- 自动轮询采集
- 支持模拟模式（无硬件测试）
- 驱动热插拔支持

### 1.2 架构设计

```
┌─────────────────────────────────────────────────────────────┐
│                   传感器驱动框架架构                         │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│  ┌─────────────────────────────────────────────────────┐   │
│  │              应用层 (Application)                    │   │
│  │                                                     │   │
│  │  • sensor_init_all()       // 初始化所有驱动       │   │
│  │  • sensor_read_all()       // 读取所有传感器       │   │
│  │  • sensor_collector_start() // 启动采集线程        │   │
│  │                                                     │   │
│  └────────────────────┬────────────────────────────────┘   │
│                       │                                     │
│  ┌────────────────────┴────────────────────────────────┐   │
│  │              驱动管理层 (Driver Manager)             │   │
│  │                                                     │   │
│  │  ┌─────────────────────────────────────────────┐   │   │
│  │  │         驱动注册表 (g_drivers[8])            │   │   │
│  │  │  [0] ──▶ i2c_driver                         │   │   │
│  │  │  [1] ──▶ spi_driver                         │   │   │
│  │  │  [2] ──▶ NULL (可扩展)                      │   │   │
│  │  │  ...                                        │   │   │
│  │  │  g_driver_count = 2                         │   │   │
│  │  └─────────────────────────────────────────────┘   │   │
│  │                                                     │   │
│  │  功能：                                             │   │
│  │  • sensor_register_driver()  // 注册驱动          │   │
│  │  • 驱动遍历调用                                     │   │
│  │                                                     │   │
│  └────────────────────┬────────────────────────────────┘   │
│                       │                                     │
│  ┌────────────────────┴────────────────────────────────┐   │
│  │              驱动实现层 (Driver Implementation)      │   │
│  │                                                     │   │
│  │  ┌─────────────┐        ┌─────────────┐            │   │
│  │  │  I2C Driver │        │  SPI Driver │            │   │
│  │  │  (温湿度)   │        │  (压力)     │            │   │
│  │  ├─────────────┤        ├─────────────┤            │   │
│  │  │ • init()    │        │ • init()    │            │   │
│  │  │ • read_data()│        │ • read_data()│            │   │
│  │  │ • close()   │        │ • close()   │            │   │
│  │  └──────┬──────┘        └──────┬──────┘            │   │
│  │         │                      │                    │   │
│  │         ▼                      ▼                    │   │
│  │  ┌─────────────┐        ┌─────────────┐            │   │
│  │  │ /dev/i2c-1  │        │/dev/spidev0.0│           │   │
│  │  │  (I2C总线)  │        │  (SPI总线)   │           │   │
│  │  └──────┬──────┘        └──────┬──────┘            │   │
│  │         │                      │                    │   │
│  │         ▼                      ▼                    │   │
│  │  ┌─────────────┐        ┌─────────────┐            │   │
│  │  │ I2C传感器   │        │ SPI传感器   │            │   │
│  │  │ (如SHT30)   │        │ (如BMP280)  │            │   │
│  │  └─────────────┘        └─────────────┘            │   │
│  │                                                     │   │
│  └─────────────────────────────────────────────────────┘   │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

### 1.3 核心数据结构

#### 传感器数据结构

```c
/* 传感器数据结构 */
typedef struct {
    float temperature;    /* 温度 (°C)，范围 -40 ~ 85 */
    float humidity;       /* 湿度 (%)，范围 0 ~ 100 */
    float pressure;       /* 压力 (kPa)，范围 0 ~ 200 */
    uint64_t timestamp;   /* 时间戳 (毫秒) */
} sensor_data_t;
```

#### 驱动接口定义

```c
/* 传感器驱动接口 */
typedef struct {
    const char *name;                    /* 驱动名称 */
    int (*init)(void *config);           /* 初始化函数 */
    int (*read_data)(sensor_data_t *data); /* 读取数据 */
    void (*close)(void);                  /* 关闭释放 */
} sensor_driver_t;
```

**接口说明**：

| 成员 | 类型 | 说明 |
|------|------|------|
| `name` | const char* | 驱动名称，用于日志识别 |
| `init` | int (*)(void*) | 初始化函数，config为配置指针，返回0成功 |
| `read_data` | int (*)(sensor_data_t*) | 读取传感器数据，返回0成功 |
| `close` | void (*)(void) | 关闭驱动，释放资源 |

### 1.4 API接口说明

#### 驱动注册与管理

```c
/**
 * @brief 注册传感器驱动
 * @param driver 驱动结构体指针
 * @return 0 成功，-1 失败（驱动表已满）
 * @note 必须在sensor_init_all()之前注册
 */
int sensor_register_driver(const sensor_driver_t *driver);

/**
 * @brief 初始化所有已注册驱动
 * @return EG_OK 成功，EG_ERR_GENERAL 部分驱动初始化失败
 * @note 依次调用每个驱动的init()函数
 */
int sensor_init_all(void);

/**
 * @brief 从所有驱动读取数据并汇总
 * @param data 输出参数，汇总后的传感器数据
 * @return 成功读取的驱动数量
 * @note 对每个驱动调用read_data()，取平均值或最新值
 */
int sensor_read_all(sensor_data_t *data);

/**
 * @brief 关闭所有驱动
 * @note 依次调用每个驱动的close()函数
 */
void sensor_close_all(void);
```

#### 采集线程控制

```c
/**
 * @brief 启动数据采集线程（定时读传感器写入data_model）
 * @param poll_interval_ms 轮询间隔（毫秒）
 * @return 0 成功，-1 失败
 * @note 创建独立线程周期性采集
 */
int sensor_collector_start(int poll_interval_ms);

/**
 * @brief 停止数据采集线程
 * @note 停止线程并等待退出
 */
void sensor_collector_stop(void);
```

### 1.5 内置驱动

| 驱动 | 获取函数 | 接口类型 | 传感器类型 | 模拟数据 |
|------|---------|---------|-----------|---------|
| I2C驱动 | `i2c_get_driver()` | I2C | 温湿度 | 随机温度20-30°C |
| SPI驱动 | `spi_get_driver()` | SPI | 压力 | 随机压力100-110kPa |

### 1.6 使用示例

#### 示例1：基础使用

```c
#include "sensor_driver.h"
#include "i2c_driver.h"
#include "spi_driver.h"
#include "logger.h"

void init_sensors(void) {
    // 注册驱动
    sensor_register_driver(i2c_get_driver());
    sensor_register_driver(spi_get_driver());
    
    // 初始化所有驱动
    int ret = sensor_init_all();
    if (ret != EG_OK) {
        LOG_E("Failed to initialize sensor drivers");
        return;
    }
    
    // 启动采集线程（每秒一次）
    sensor_collector_start(1000);
    
    LOG_I("Sensor collector started");
}

void cleanup_sensors(void) {
    // 停止采集
    sensor_collector_stop();
    
    // 关闭所有驱动
    sensor_close_all();
    
    LOG_I("Sensor drivers stopped");
}
```

#### 示例2：手动读取数据

```c
void read_sensor_data(void) {
    sensor_data_t data;
    
    // 从所有驱动读取数据
    int count = sensor_read_all(&data);
    
    if (count > 0) {
        LOG_I("Sensor data: temp=%.2f°C, humidity=%.2f%%, pressure=%.2fkPa",
              data.temperature, data.humidity, data.pressure);
        LOG_I("Timestamp: %llu ms", data.timestamp);
    } else {
        LOG_W("No sensor data available");
    }
}
```

#### 示例3：实现自定义驱动

```c
#include "sensor_driver.h"

/* 自定义传感器驱动实现 */

static int my_sensor_init(void *config) {
    // 解析配置
    // 初始化硬件
    LOG_I("My sensor initialized");
    return 0;  // 成功
}

static int my_sensor_read(sensor_data_t *data) {
    // 读取硬件数据
    data->temperature = read_temperature_from_hardware();
    data->humidity = read_humidity_from_hardware();
    data->pressure = 0;  // 不支持
    data->timestamp = get_current_timestamp_ms();
    
    return 0;  // 成功
}

static void my_sensor_close(void) {
    // 关闭硬件
    LOG_I("My sensor closed");
}

/* 驱动结构体定义 */
static sensor_driver_t my_sensor_driver = {
    .name = "my_custom_sensor",
    .init = my_sensor_init,
    .read_data = my_sensor_read,
    .close = my_sensor_close
};

/* 获取驱动接口 */
const sensor_driver_t *my_sensor_get_driver(void) {
    return &my_sensor_driver;
}

/* 使用 */
void register_my_driver(void) {
    sensor_register_driver(my_sensor_get_driver());
}
```

### 1.7 配置参数

在`gateway.ini`的`[sensor]`段配置：

| 参数 | 说明 | 默认值 | 范围 |
|------|------|--------|------|
| `poll_interval_ms` | 采集间隔 | 1000 | ≥100ms |
| `simulate` | 模拟模式 | true | true/false |
| `i2c_device` | I2C设备路径 | /dev/i2c-1 | 有效路径 |
| `spi_device` | SPI设备路径 | /dev/spidev0.0 | 有效路径 |

### 1.8 采集线程工作流程

```
sensor_collector_thread:
    while (running) {
        for each registered driver:
            1. 调用 driver->read_data(&data)
            2. 将数据转换为寄存器值
            3. 写入 data_model:
               - 温度 ──▶ holding_register[0x0000]
               - 湿度 ──▶ holding_register[0x0001]
               - 压力 ──▶ holding_register[0x0010]
        
        sleep(poll_interval_ms)
    }
```

### 1.9 注意事项

1. **注册顺序**：驱动按注册顺序初始化和采集
2. **错误处理**：单个驱动失败不影响其他驱动
3. **数据合并**：多个驱动时，sensor_read_all()取平均值或最新值
4. **模拟模式**：`simulate=true`时自动生成随机数据
5. **硬件权限**：访问I2C/SPI设备需要root或相应组权限
6. **线程安全**：驱动实现需保证read_data()线程安全

---

## 2. I2C驱动 (i2c_driver)

### 2.1 模块概述

I2C驱动实现I2C总线接口的传感器访问，支持温湿度传感器（如SHT30、DHT12等）。提供标准的sensor_driver_t接口，可被传感器框架调用。

### 2.2 硬件接口

**I2C总线特性**：
- 两线制：SDA（数据线）、SCL（时钟线）
- 主从架构：网关为主设备，传感器为从设备
- 地址寻址：7位或10位设备地址
- 标准速率：100kHz（标准模式）、400kHz（快速模式）

**典型连接**：
```
网关 (Master)          传感器 (Slave)
┌─────────┐            ┌─────────┐
│    SDA  │◄──────────►│ SDA     │
│    SCL  │◄──────────►│ SCL     │
│    VCC  │───────────►│ VCC     │
│    GND  │───────────►│ GND     │
└─────────┘            └─────────┘
```

### 2.3 数据结构

```c
/* I2C设备配置 */
typedef struct {
    const char *device;   /* I2C设备路径，如"/dev/i2c-1" */
    uint8_t address;      /* 传感器I2C地址，如0x44 (SHT30) */
    uint32_t speed;       /* 总线速度（Hz），如100000 */
} i2c_config_t;

/* 内部状态 */
typedef struct {
    int fd;               /* 设备文件描述符 */
    i2c_config_t config;  /* 当前配置 */
    int simulate;         /* 模拟模式标志 */
} i2c_state_t;
```

### 2.4 API接口

```c
/**
 * @brief 获取I2C驱动接口
 * @return 传感器驱动结构体指针
 * @note 供sensor_register_driver()使用
 */
const sensor_driver_t *i2c_get_driver(void);

/**
 * @brief 设置I2C配置（可选）
 * @param config 配置结构体
 * @note 在sensor_init_all()之前调用
 */
void i2c_set_config(const i2c_config_t *config);
```

### 2.5 使用示例

```c
#include "i2c_driver.h"
#include "sensor_driver.h"

void setup_i2c(void) {
    // 自定义配置（可选，否则使用默认值）
    i2c_config_t config = {
        .device = "/dev/i2c-1",
        .address = 0x44,  // SHT30地址
        .speed = 100000   // 100kHz
    };
    i2c_set_config(&config);
    
    // 注册到传感器框架
    sensor_register_driver(i2c_get_driver());
}
```

### 2.6 模拟模式

当`gateway.ini`中`sensor.simulate=true`或硬件不可用时：

```c
// 生成模拟数据
data->temperature = 20.0 + (rand() % 100) / 10.0;  // 20.0 ~ 30.0°C
data->humidity = 40.0 + (rand() % 400) / 10.0;     // 40.0 ~ 80.0%
data->pressure = 0;  // I2C传感器不支持压力
data->timestamp = get_timestamp_ms();
```

### 2.7 注意事项

1. **设备权限**：确保用户有`/dev/i2c-*`读写权限
2. **地址冲突**：检查I2C总线上设备地址是否冲突
3. **上拉电阻**：确保SDA/SCL线有合适的上拉电阻
4. **线缆长度**：I2C总线长度建议不超过1米
5. **错误恢复**：通信失败时自动重试3次

---

## 3. SPI驱动 (spi_driver)

### 3.1 模块概述

SPI驱动实现SPI总线接口的传感器访问，支持压力传感器（如BMP280、MS5611等）。提供标准的sensor_driver_t接口，可被传感器框架调用。

### 3.2 硬件接口

**SPI总线特性**：
- 四线制：MOSI、MISO、SCLK、CS
- 全双工通信
- 多从机支持（每个从机独立CS）
- 高速传输：可达MHz级别

**典型连接**：
```
网关 (Master)          传感器 (Slave)
┌─────────┐            ┌─────────┐
│   MOSI  │───────────►│ MOSI    │
│   MISO  │◄───────────│ MISO    │
│   SCLK  │───────────►│ SCLK    │
│   CS    │───────────►│ CS      │
│   VCC   │───────────►│ VCC     │
│   GND   │───────────►│ GND     │
└─────────┘            └─────────┘
```

### 3.3 数据结构

```c
/* SPI设备配置 */
typedef struct {
    const char *device;   /* SPI设备路径，如"/dev/spidev0.0" */
    uint32_t speed;       /* 时钟频率（Hz），如500000 */
    uint8_t mode;         /* SPI模式（0-3） */
    uint8_t bits;         /* 每字位数（8/16） */
} spi_config_t;

/* 内部状态 */
typedef struct {
    int fd;               /* 设备文件描述符 */
    spi_config_t config;  /* 当前配置 */
    int simulate;         /* 模拟模式标志 */
} spi_state_t;
```

**SPI模式说明**：

| 模式 | CPOL | CPHA | 时钟极性 | 采样边沿 |
|------|------|------|---------|---------|
| 0 | 0 | 0 | 低电平空闲 | 上升沿 |
| 1 | 0 | 1 | 低电平空闲 | 下降沿 |
| 2 | 1 | 0 | 高电平空闲 | 下降沿 |
| 3 | 1 | 1 | 高电平空闲 | 上升沿 |

### 3.4 API接口

```c
/**
 * @brief 获取SPI驱动接口
 * @return 传感器驱动结构体指针
 * @note 供sensor_register_driver()使用
 */
const sensor_driver_t *spi_get_driver(void);

/**
 * @brief 设置SPI配置（可选）
 * @param config 配置结构体
 * @note 在sensor_init_all()之前调用
 */
void spi_set_config(const spi_config_t *config);
```

### 3.5 使用示例

```c
#include "spi_driver.h"
#include "sensor_driver.h"

void setup_spi(void) {
    // 自定义配置（可选）
    spi_config_t config = {
        .device = "/dev/spidev0.0",
        .speed = 500000,   // 500kHz
        .mode = 0,         // CPOL=0, CPHA=0
        .bits = 8          // 8位传输
    };
    spi_set_config(&config);
    
    // 注册到传感器框架
    sensor_register_driver(spi_get_driver());
}
```

### 3.6 模拟模式

当`gateway.ini`中`sensor.simulate=true`或硬件不可用时：

```c
// 生成模拟数据
data->temperature = 0;  // SPI传感器不支持温度
data->humidity = 0;     // SPI传感器不支持湿度
data->pressure = 100.0 + (rand() % 100) / 10.0;  // 100.0 ~ 110.0 kPa
data->timestamp = get_timestamp_ms();
```

### 3.7 注意事项

1. **设备权限**：确保用户有`/dev/spidev*`读写权限
2. **SPI模式**：根据传感器数据手册选择正确的CPOL/CPHA
3. **时钟速度**：不超过传感器支持的最大时钟频率
4. **CS信号**：每次传输前拉低CS，传输后拉高
5. **线缆长度**：SPI适合PCB板级通信，线缆建议不超过30cm
6. **电平匹配**：确保主从设备电平兼容（3.3V/5V）

---

## 4. 驱动模块关系图

```
┌─────────────────────────────────────────────────────────────┐
│                    驱动模块整体架构                          │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│  ┌─────────────────────────────────────────────────────┐   │
│  │              传感器框架 (sensor_driver)              │   │
│  │                                                     │   │
│  │  • 驱动注册表管理                                    │   │
│  │  • 统一采集接口                                      │   │
│  │  • 定时轮询线程                                      │   │
│  │                                                     │   │
│  └────────────────────┬────────────────────────────────┘   │
│                       │                                     │
│         ┌─────────────┼─────────────┐                      │
│         │             │             │                      │
│         ▼             ▼             ▼                      │
│  ┌───────────┐  ┌───────────┐  ┌───────────┐              │
│  │ i2c_driver│  │ spi_driver│  │ 自定义驱动 │  ...         │
│  │ (内置)    │  │ (内置)    │  │ (可扩展)  │              │
│  └─────┬─────┘  └─────┬─────┘  └─────┬─────┘              │
│        │              │              │                     │
│        ▼              ▼              ▼                     │
│  ┌───────────┐  ┌───────────┐  ┌───────────┐              │
│  │ /dev/i2c-1│  │/dev/spidev│  │ 其他接口   │              │
│  │           │  │   0.0     │  │           │              │
│  └─────┬─────┘  └─────┬─────┘  └─────┬─────┘              │
│        │              │              │                     │
│        ▼              ▼              ▼                     │
│  ┌───────────┐  ┌───────────┐  ┌───────────┐              │
│  │ I2C传感器 │  │ SPI传感器 │  │ 其他传感器 │              │
│  │ (温湿度)  │  │ (压力)    │  │           │              │
│  └───────────┘  └───────────┘  └───────────┘              │
│                                                             │
│  数据流向：                                                  │
│  传感器 ──▶ 驱动 ──▶ 传感器框架 ──▶ data_model              │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

---

## 5. 扩展新驱动指南

### 5.1 驱动开发步骤

1. **创建驱动文件**：`src/driver/my_sensor_driver.c` 和 `.h`

2. **实现驱动接口**：
```c
static int my_init(void *config);
static int my_read(sensor_data_t *data);
static void my_close(void);

static sensor_driver_t my_driver = {
    .name = "my_sensor",
    .init = my_init,
    .read_data = my_read,
    .close = my_close
};
```

3. **注册到系统**：在`main.c`中
```c
sensor_register_driver(my_get_driver());
```

4. **添加配置项**：在`gateway.ini`中添加配置段
```ini
[my_sensor]
enable = true
param1 = value1
```

### 5.2 驱动开发规范

1. **错误处理**：返回0表示成功，非0表示失败
2. **资源管理**：init中分配的资源在close中释放
3. **线程安全**：read_data可能被多线程调用
4. **模拟支持**：支持simulate模式便于测试
5. **日志记录**：使用LOG_I/W/E记录关键操作

---

## 6. 版本历史

| 版本 | 日期 | 修改内容 |
|------|------|---------|
| 1.0.0 | 2024-01 | 初始版本，I2C/SPI驱动 |

---

**文档维护**：Industrial Edge Gateway Team  
**最后更新**：2024年

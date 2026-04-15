#ifndef __EDGE_GATEWAY_SENSOR_DRIVER_H__
#define __EDGE_GATEWAY_SENSOR_DRIVER_H__

#include "common.h"

/* 传感器数据结构 */
typedef struct {
    float temperature;    /* 温度 (°C) */
    float humidity;       /* 湿度 (%) */
    float pressure;       /* 压力 (kPa) */
    uint64_t timestamp;   /* 时间戳 (ms) */
} sensor_data_t;

/* 传感器驱动接口 */
typedef struct {
    const char *name;
    int (*init)(void *config);
    int (*read_data)(sensor_data_t *data);
    void (*close)(void);
} sensor_driver_t;

/* 最大驱动数 */
#define MAX_SENSOR_DRIVERS 8

/* 注册驱动 */
int sensor_register_driver(const sensor_driver_t *driver);

/* 初始化所有已注册驱动 */
int sensor_init_all(void);

/* 从所有驱动读取数据并汇总 */
int sensor_read_all(sensor_data_t *data);

/* 关闭所有驱动 */
void sensor_close_all(void);

/* 启动数据采集线程（定时读传感器写入data_model） */
int sensor_collector_start(int poll_interval_ms);

/* 停止数据采集线程 */
void sensor_collector_stop(void);

#endif

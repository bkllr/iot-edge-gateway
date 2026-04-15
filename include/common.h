#ifndef __EDGE_GATEWAY_COMMON_H__
#define __EDGE_GATEWAY_COMMON_H__

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>

/* 版本信息 */
#define EG_VERSION_MAJOR  1
#define EG_VERSION_MINOR  0
#define EG_VERSION_PATCH  0
#define EG_VERSION_STRING "1.0.0"
#define EG_PROJECT_NAME   "Industrial Edge Gateway"

/* 错误码 */
typedef enum {
    EG_OK = 0,
    EG_ERR_GENERAL = -1,
    EG_ERR_NOMEM = -2,
    EG_ERR_INVALID_PARAM = -3,
    EG_ERR_NOT_FOUND = -4,
    EG_ERR_TIMEOUT = -5,
    EG_ERR_IO = -6,
    EG_ERR_CONFIG = -7,
    EG_ERR_PROTOCOL = -8,
    EG_ERR_CONNECT = -9,
    EG_ERR_BUSY = -10,
    EG_ERR_NOT_INIT = -11,
} eg_error_t;

/* 日志级别 */
typedef enum {
    LOG_LEVEL_DEBUG = 0,
    LOG_LEVEL_INFO,
    LOG_LEVEL_WARN,
    LOG_LEVEL_ERROR,
    LOG_LEVEL_NONE,
} log_level_t;

/* 全局运行标志 */
extern volatile int g_running;

/* 通用宏 */
#define EG_UNUSED(x) (void)(x)
#define EG_ARRAY_SIZE(arr) (sizeof(arr) / sizeof((arr)[0]))
#define EG_MAX(a, b) ((a) > (b) ? (a) : (b))
#define EG_MIN(a, b) ((a) < (b) ? (a) : (b))

/* 寄存器地址定义 */
#define REG_ADDR_TEMP_HUMIDITY_BASE  0x0000  /* 温湿度传感器 0x0000-0x000F */
#define REG_ADDR_PRESSURE_BASE       0x0010  /* 压力传感器 0x0010-0x001F */
#define REG_ADDR_RTU_BASE            0x0100  /* RTU从站数据 0x0100-0x01FF */
#define REG_ADDR_TCP_CLIENT_BASE     0x0200  /* TCP客户端数据 0x0200-0x02FF */

/* 寄存器数量 */
#define REG_HOLDING_COUNT    1024
#define REG_INPUT_COUNT      1024
#define REG_COIL_COUNT       256
#define REG_DISCRETE_COUNT   256

#endif /* __EDGE_GATEWAY_COMMON_H__ */

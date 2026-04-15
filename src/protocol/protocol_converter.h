#ifndef __EDGE_GATEWAY_PROTOCOL_CONVERTER_H__
#define __EDGE_GATEWAY_PROTOCOL_CONVERTER_H__

#include "common.h"

/* 转换统计信息 */
typedef struct {
    uint32_t rtu_to_tcp_count;    /* RTU->TCP 转换次数 */
    uint32_t tcp_to_rtu_count;    /* TCP->RTU 转换次数 */
    uint32_t error_count;         /* 错误次数 */
    time_t   last_convert_time;   /* 最后一次转换时间 */
} converter_stats_t;

/* 初始化协议转换引擎 */
int protocol_converter_init(void);

/* 启动转换线程 */
int protocol_converter_start(void);

/* 停止转换引擎 */
void protocol_converter_stop(void);

/* 获取转换统计 */
void protocol_converter_get_stats(converter_stats_t *stats);

#endif

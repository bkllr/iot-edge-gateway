#ifndef __EDGE_GATEWAY_MODBUS_RTU_MASTER_H__
#define __EDGE_GATEWAY_MODBUS_RTU_MASTER_H__

#include "common.h"

/* RTU从站设备信息 */
typedef struct {
    int slave_addr;          /* 从站地址 */
    int read_start_addr;     /* 读取起始寄存器地址 */
    int read_count;          /* 读取寄存器数量 */
    int error_count;         /* 累计错误数 */
    int success_count;       /* 累计成功数 */
} rtu_slave_t;

/* 初始化 RTU 主站 */
int modbus_rtu_master_init(void);

/* 启动 RTU 轮询线程 */
int modbus_rtu_master_start(void);

/* 停止 RTU 主站 */
void modbus_rtu_master_stop(void);

/* 获取从站统计信息 */
int modbus_rtu_master_get_slave_count(void);

/* 向指定从站写入寄存器（用于TCP->RTU转发） */
int modbus_rtu_master_write_registers(int slave_addr, int start_addr, int count, const uint16_t *values);

#endif

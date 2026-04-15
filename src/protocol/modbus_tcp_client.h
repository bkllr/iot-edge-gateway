#ifndef __EDGE_GATEWAY_MODBUS_TCP_CLIENT_H__
#define __EDGE_GATEWAY_MODBUS_TCP_CLIENT_H__

#include "common.h"

/* 初始化 Modbus TCP 客户端 */
int modbus_tcp_client_init(void);

/* 启动轮询线程 */
int modbus_tcp_client_start(void);

/* 停止客户端 */
void modbus_tcp_client_stop(void);

/* 获取连接状态 */
bool modbus_tcp_client_is_connected(void);

/* 手动写入远程从站寄存器 */
int modbus_tcp_client_write_registers(int start_addr, int count, const uint16_t *values);

#endif

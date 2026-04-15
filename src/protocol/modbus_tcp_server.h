#ifndef __EDGE_GATEWAY_MODBUS_TCP_SERVER_H__
#define __EDGE_GATEWAY_MODBUS_TCP_SERVER_H__

#include "common.h"

/* 初始化 Modbus TCP 服务端 */
int modbus_tcp_server_init(void);

/* 启动服务端线程 */
int modbus_tcp_server_start(void);

/* 停止服务端 */
void modbus_tcp_server_stop(void);

/* 获取当前连接数 */
int modbus_tcp_server_get_connections(void);

#endif

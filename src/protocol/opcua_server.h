#ifndef __EDGE_GATEWAY_OPCUA_SERVER_H__
#define __EDGE_GATEWAY_OPCUA_SERVER_H__

#include "common.h"

/* 初始化 OPC UA 服务端 */
int opcua_server_init(void);

/* 启动 OPC UA 服务端线程 */
int opcua_server_start(void);

/* 停止 OPC UA 服务端 */
void opcua_server_stop(void);

#endif

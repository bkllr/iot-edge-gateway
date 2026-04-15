#ifndef __EDGE_GATEWAY_WEB_SERVER_H__
#define __EDGE_GATEWAY_WEB_SERVER_H__

#include "common.h"

/* 初始化 Web 服务器 */
int web_server_init(void);

/* 启动 Web 服务器线程 */
int web_server_start(void);

/* 停止 Web 服务器 */
void web_server_stop(void);

/* 获取 Web 服务器端口 */
int web_server_get_port(void);

#endif

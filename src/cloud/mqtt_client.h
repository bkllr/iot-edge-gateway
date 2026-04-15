#ifndef __EDGE_GATEWAY_MQTT_CLIENT_H__
#define __EDGE_GATEWAY_MQTT_CLIENT_H__

#include "common.h"

/* 初始化MQTT客户端 */
int mqtt_client_init(void);

/* 启动MQTT线程（定时上报+订阅下行） */
int mqtt_client_start(void);

/* 停止MQTT客户端 */
void mqtt_client_stop(void);

/* 手动发布一条消息 */
int mqtt_client_publish(const char *topic, const char *payload);

/* 获取连接状态 */
bool mqtt_client_is_connected(void);

#endif

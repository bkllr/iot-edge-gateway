#include "mqtt_client.h"
#include "data_model.h"
#include "config_manager.h"
#include "logger.h"

/* 条件编译：如果没有 MQTT 库，提供空实现 */
#ifdef NO_MQTT

int mqtt_client_init(void)
{
    LOG_I("MQTT client disabled (compiled without MQTT support)");
    return EG_OK;
}

int mqtt_client_start(void)
{
    return EG_OK;
}

void mqtt_client_stop(void)
{
}

int mqtt_client_publish(const char *topic, const char *payload)
{
    (void)topic;
    (void)payload;
    return EG_ERR_NOT_INIT;
}

bool mqtt_client_is_connected(void)
{
    return false;
}

#else /* NO_MQTT */

#include "MQTTClient.h"
#include <time.h>

/* 内部数据结构 */
typedef struct {
    MQTTClient client;
    pthread_t thread;
    volatile int running;
    volatile int connected;
    /* 配置 */
    char broker_url[256];   /* "tcp://host:port" 格式 */
    char client_id[64];
    char username[64];
    char password[64];
    char pub_topic[128];
    char sub_topic[128];
    int interval_ms;
    bool enable;
} mqtt_ctx_t;

static mqtt_ctx_t g_mqtt;

/* 前向声明 */
static void connection_lost_cb(void *context, char *cause);
static int message_arrived_cb(void *context, char *topicName, int topicLen, MQTTClient_message *message);
static int mqtt_connect(void);
static void build_json_payload(char *buffer, size_t size);
static void *mqtt_thread(void *arg);

/* 连接丢失回调 */
static void connection_lost_cb(void *context, char *cause)
{
    EG_UNUSED(context);
    LOG_W("MQTT connection lost: %s", cause ? cause : "unknown");
    g_mqtt.connected = 0;
}

/* 消息到达回调 - 处理下行控制命令 */
static int message_arrived_cb(void *context, char *topicName, int topicLen, MQTTClient_message *message)
{
    EG_UNUSED(context);
    EG_UNUSED(topicLen);

    char *payload = (char *)message->payload;
    int payloadlen = message->payloadlen;
    
    /* 确保字符串以null结尾 */
    char json_str[256];
    int copy_len = payloadlen < (int)(sizeof(json_str) - 1) ? payloadlen : (int)(sizeof(json_str) - 1);
    memcpy(json_str, payload, copy_len);
    json_str[copy_len] = '\0';
    
    /* 简单JSON解析: {"register": 100, "value": 1234} */
    int reg = -1;
    int val = -1;
    
    /* 查找 register 字段 */
    char *reg_ptr = strstr(json_str, "\"register\"");
    if (reg_ptr) {
        reg_ptr = strchr(reg_ptr, ':');
        if (reg_ptr) {
            reg = atoi(reg_ptr + 1);
        }
    }
    
    /* 查找 value 字段 */
    char *val_ptr = strstr(json_str, "\"value\"");
    if (val_ptr) {
        val_ptr = strchr(val_ptr, ':');
        if (val_ptr) {
            val = atoi(val_ptr + 1);
        }
    }
    
    if (reg >= 0 && reg < REG_HOLDING_COUNT && val >= 0) {
        data_model_write_holding_register((uint16_t)reg, (uint16_t)val);
        LOG_I("Received control command: reg=%d, val=%d", reg, val);
    } else {
        LOG_W("Invalid control command: reg=%d, val=%d", reg, val);
    }
    
    MQTTClient_freeMessage(&message);
    MQTTClient_free(topicName);
    
    return 1;  /* 消息已处理 */
}

/* 内部连接函数 */
static int mqtt_connect(void)
{
    MQTTClient_connectOptions conn_opts = MQTTClient_connectOptions_initializer;
    
    conn_opts.keepAliveInterval = 60;
    conn_opts.cleansession = 1;
    
    /* 设置认证信息 */
    if (strlen(g_mqtt.username) > 0) {
        conn_opts.username = g_mqtt.username;
    }
    if (strlen(g_mqtt.password) > 0) {
        conn_opts.password = g_mqtt.password;
    }
    
    int rc = MQTTClient_connect(g_mqtt.client, &conn_opts);
    if (rc != MQTTCLIENT_SUCCESS) {
        LOG_E("MQTT connect failed: %d", rc);
        return EG_ERR_CONNECT;
    }
    
    /* 订阅下行主题 */
    if (strlen(g_mqtt.sub_topic) > 0) {
        rc = MQTTClient_subscribe(g_mqtt.client, g_mqtt.sub_topic, 1);
        if (rc != MQTTCLIENT_SUCCESS) {
            LOG_W("MQTT subscribe failed: %d", rc);
            /* 订阅失败不认为是致命错误，继续 */
        } else {
            LOG_I("MQTT subscribed to: %s", g_mqtt.sub_topic);
        }
    }
    
    g_mqtt.connected = 1;
    LOG_I("MQTT connected to %s", g_mqtt.broker_url);
    
    return EG_OK;
}

/* 构建JSON数据负载 */
static void build_json_payload(char *buffer, size_t size)
{
    data_model_t *model = data_model_get_instance();
    
    /* 获取当前时间戳 */
    time_t now = time(NULL);
    
    /* 读取传感器数据（输入寄存器） */
    uint16_t temp_raw = 0, humid_raw = 0, pressure_raw = 0;
    uint16_t rtu_reg0 = 0;
    
    if (model != NULL) {
        pthread_rwlock_rdlock(&model->input_lock);
        temp_raw = model->input_registers[REG_ADDR_TEMP_HUMIDITY_BASE];
        humid_raw = model->input_registers[REG_ADDR_TEMP_HUMIDITY_BASE + 1];
        pressure_raw = model->input_registers[REG_ADDR_PRESSURE_BASE];
        pthread_rwlock_unlock(&model->input_lock);
        
        pthread_rwlock_rdlock(&model->holding_lock);
        rtu_reg0 = model->holding_registers[REG_ADDR_RTU_BASE];
        pthread_rwlock_unlock(&model->holding_lock);
    }
    
    /* 转换为浮点数（除以10.0） */
    double temperature = temp_raw / 10.0;
    double humidity = humid_raw / 10.0;
    double pressure = pressure_raw / 10.0;
    
    /* 构建JSON */
    snprintf(buffer, size,
        "{\"timestamp\":%ld,\"temperature\":%.1f,\"humidity\":%.1f,\"pressure\":%.1f,\"rtu_slave1_reg0\":%d}",
        (long)now, temperature, humidity, pressure, rtu_reg0);
}

/* MQTT工作线程 */
static void *mqtt_thread(void *arg)
{
    EG_UNUSED(arg);
    
    /* 首次连接 */
    int rc = mqtt_connect();
    if (rc != EG_OK) {
        LOG_W("Initial MQTT connection failed, will retry...");
    }
    
    int retry_delay = 1;  /* 初始重连延迟1秒 */
    char payload[512];
    
    while (g_mqtt.running) {
        if (!g_mqtt.connected) {
            /* 重连逻辑 - 指数退避 */
            LOG_I("MQTT reconnecting in %d seconds...", retry_delay);
            
            for (int i = 0; i < retry_delay && g_mqtt.running; i++) {
                sleep(1);
            }
            
            if (!g_mqtt.running) break;
            
            rc = mqtt_connect();
            if (rc == EG_OK) {
                retry_delay = 1;  /* 重置延迟 */
            } else {
                /* 指数退避，最大30秒 */
                retry_delay *= 2;
                if (retry_delay > 30) {
                    retry_delay = 30;
                }
            }
        } else {
            /* 已连接，正常发布数据 */
            build_json_payload(payload, sizeof(payload));
            
            MQTTClient_message pubmsg = MQTTClient_message_initializer;
            MQTTClient_deliveryToken token;
            
            pubmsg.payload = payload;
            pubmsg.payloadlen = (int)strlen(payload);
            pubmsg.qos = 1;
            pubmsg.retained = 0;
            
            rc = MQTTClient_publishMessage(g_mqtt.client, g_mqtt.pub_topic, &pubmsg, &token);
            if (rc == MQTTCLIENT_SUCCESS) {
                rc = MQTTClient_waitForCompletion(g_mqtt.client, token, 5000);
                if (rc == MQTTCLIENT_SUCCESS) {
                    LOG_D("MQTT published: %s", payload);
                } else {
                    LOG_W("MQTT publish timeout or failed: %d", rc);
                }
            } else {
                LOG_W("MQTT publish failed: %d", rc);
                g_mqtt.connected = 0;  /* 标记为断开，触发重连 */
            }
            
            /* 等待下一个周期 */
            for (int i = 0; i < g_mqtt.interval_ms / 100 && g_mqtt.running; i++) {
                usleep(100000);  /* 100ms */
            }
        }
    }
    
    LOG_I("MQTT thread exiting");
    return NULL;
}

/* 初始化MQTT客户端 */
int mqtt_client_init(void)
{
    memset(&g_mqtt, 0, sizeof(g_mqtt));
    
    /* 从配置读取 */
    g_mqtt.enable = config_get_bool("mqtt", "enable", false);
    if (!g_mqtt.enable) {
        LOG_I("MQTT disabled");
        return EG_OK;
    }
    
    /* 读取主机和端口，构建broker_url */
    const char *host = config_get_string("mqtt", "host", "localhost");
    int port = config_get_int("mqtt", "port", 1883);
    snprintf(g_mqtt.broker_url, sizeof(g_mqtt.broker_url), "tcp://%s:%d", host, port);
    
    /* 读取其他配置 */
    const char *client_id = config_get_string("mqtt", "client_id", "edge_gateway");
    strncpy(g_mqtt.client_id, client_id, sizeof(g_mqtt.client_id) - 1);
    g_mqtt.client_id[sizeof(g_mqtt.client_id) - 1] = '\0';
    
    const char *username = config_get_string("mqtt", "username", "");
    strncpy(g_mqtt.username, username, sizeof(g_mqtt.username) - 1);
    g_mqtt.username[sizeof(g_mqtt.username) - 1] = '\0';
    
    const char *password = config_get_string("mqtt", "password", "");
    strncpy(g_mqtt.password, password, sizeof(g_mqtt.password) - 1);
    g_mqtt.password[sizeof(g_mqtt.password) - 1] = '\0';
    
    const char *pub_topic = config_get_string("mqtt", "pub_topic", "edge/gateway/data");
    strncpy(g_mqtt.pub_topic, pub_topic, sizeof(g_mqtt.pub_topic) - 1);
    g_mqtt.pub_topic[sizeof(g_mqtt.pub_topic) - 1] = '\0';
    
    const char *sub_topic = config_get_string("mqtt", "sub_topic", "edge/gateway/control");
    strncpy(g_mqtt.sub_topic, sub_topic, sizeof(g_mqtt.sub_topic) - 1);
    g_mqtt.sub_topic[sizeof(g_mqtt.sub_topic) - 1] = '\0';
    
    g_mqtt.interval_ms = config_get_int("mqtt", "interval_ms", 5000);
    if (g_mqtt.interval_ms < 1000) {
        g_mqtt.interval_ms = 1000;  /* 最小1秒 */
    }
    
    /* 创建MQTT客户端 */
    int rc = MQTTClient_create(&g_mqtt.client, g_mqtt.broker_url, g_mqtt.client_id,
                               MQTTCLIENT_PERSISTENCE_NONE, NULL);
    if (rc != MQTTCLIENT_SUCCESS) {
        LOG_E("MQTTClient_create failed: %d", rc);
        return EG_ERR_GENERAL;
    }
    
    /* 设置回调 */
    rc = MQTTClient_setCallbacks(g_mqtt.client, NULL, connection_lost_cb,
                                  message_arrived_cb, NULL);
    if (rc != MQTTCLIENT_SUCCESS) {
        LOG_E("MQTTClient_setCallbacks failed: %d", rc);
        MQTTClient_destroy(&g_mqtt.client);
        return EG_ERR_GENERAL;
    }
    
    LOG_I("MQTT client initialized: %s, client_id=%s", g_mqtt.broker_url, g_mqtt.client_id);
    
    return EG_OK;
}

/* 启动MQTT线程 */
int mqtt_client_start(void)
{
    if (!g_mqtt.enable) {
        LOG_I("MQTT is disabled, not starting");
        return EG_OK;
    }
    
    if (g_mqtt.running) {
        LOG_W("MQTT client already running");
        return EG_ERR_BUSY;
    }
    
    g_mqtt.running = 1;
    
    int rc = pthread_create(&g_mqtt.thread, NULL, mqtt_thread, NULL);
    if (rc != 0) {
        LOG_E("Failed to create MQTT thread: %s", strerror(rc));
        g_mqtt.running = 0;
        return EG_ERR_GENERAL;
    }
    
    LOG_I("MQTT client started");
    
    return EG_OK;
}

/* 停止MQTT客户端 */
void mqtt_client_stop(void)
{
    if (!g_mqtt.enable || !g_mqtt.running) {
        return;
    }
    
    g_mqtt.running = 0;
    
    /* 等待线程结束 */
    pthread_join(g_mqtt.thread, NULL);
    
    /* 断开连接 */
    if (g_mqtt.connected) {
        MQTTClient_disconnect(g_mqtt.client, 10000);
        g_mqtt.connected = 0;
    }
    
    /* 销毁客户端 */
    MQTTClient_destroy(&g_mqtt.client);
    
    LOG_I("MQTT client stopped");
}

/* 手动发布消息 */
int mqtt_client_publish(const char *topic, const char *payload)
{
    if (!g_mqtt.enable) {
        return EG_ERR_NOT_INIT;
    }
    
    if (!g_mqtt.connected) {
        LOG_W("MQTT not connected, cannot publish");
        return EG_ERR_CONNECT;
    }
    
    MQTTClient_message pubmsg = MQTTClient_message_initializer;
    MQTTClient_deliveryToken token;
    
    pubmsg.payload = (void *)payload;
    pubmsg.payloadlen = (int)strlen(payload);
    pubmsg.qos = 1;
    pubmsg.retained = 0;
    
    int rc = MQTTClient_publishMessage(g_mqtt.client, topic, &pubmsg, &token);
    if (rc != MQTTCLIENT_SUCCESS) {
        LOG_E("MQTT publish failed: %d", rc);
        return EG_ERR_GENERAL;
    }
    
    rc = MQTTClient_waitForCompletion(g_mqtt.client, token, 5000);
    if (rc != MQTTCLIENT_SUCCESS) {
        LOG_W("MQTT publish wait failed: %d", rc);
        return EG_ERR_TIMEOUT;
    }
    
    LOG_I("MQTT published to %s: %s", topic, payload);
    
    return EG_OK;
}

/* 获取连接状态 */
bool mqtt_client_is_connected(void)
{
    return g_mqtt.connected ? true : false;
}

#endif /* NO_MQTT */

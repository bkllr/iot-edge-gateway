#ifndef __EDGE_GATEWAY_OTA_MANAGER_H__
#define __EDGE_GATEWAY_OTA_MANAGER_H__

#include "common.h"

/* OTA 升级状态 */
typedef enum {
    OTA_STATE_IDLE = 0,
    OTA_STATE_DOWNLOADING,
    OTA_STATE_VERIFYING,
    OTA_STATE_UPGRADING,
    OTA_STATE_SUCCESS,
    OTA_STATE_FAILED,
} ota_state_t;

/* OTA 升级进度信息 */
typedef struct {
    ota_state_t state;
    int progress_percent;   /* 下载进度 0-100 */
    char message[256];      /* 状态消息 */
    char current_version[32];
    char new_version[32];
} ota_status_t;

/* 初始化 OTA 管理器 */
int ota_manager_init(void);

/* 销毁 OTA 管理器 */
void ota_manager_destroy(void);

/* 启动 OTA 升级（异步，在独立线程中执行） */
int ota_start_upgrade(const char *url, const char *expected_md5);

/* 获取当前 OTA 状态 */
void ota_get_status(ota_status_t *status);

/* 处理 MQTT 下发的 OTA 命令 JSON
 * 格式: {"cmd":"ota","url":"http://...","md5":"..."}
 * 返回 0 表示成功解析并启动升级 */
int ota_handle_mqtt_command(const char *json_str);

#endif

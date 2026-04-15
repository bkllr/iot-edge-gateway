/*
 * @file config_manager.h
 * @brief 配置管理器头文件
 * @author Industrial Edge Gateway Team
 * @version 1.0.0
 * @date 2024
 *
 * 提供INI格式配置文件的解析、查询和热加载功能。
 * 支持通过 inotify 监控文件变更并自动重新加载。
 */

#ifndef __EDGE_GATEWAY_CONFIG_MANAGER_H__
#define __EDGE_GATEWAY_CONFIG_MANAGER_H__

#include "common.h"

/* 最大配置项数量 */
#define CONFIG_MAX_ITEMS        256
/* 最大回调函数数量 */
#define CONFIG_MAX_CALLBACKS    8
/* 最大字符串长度 */
#define CONFIG_MAX_SECTION_LEN  64
#define CONFIG_MAX_KEY_LEN      64
#define CONFIG_MAX_VALUE_LEN    256
#define CONFIG_MAX_FILE_LEN     256

/* 配置变更回调函数类型 */
typedef void (*config_change_callback_t)(const char *section, const char *key,
                                          const char *value, void *user_data);

/**
 * @brief 初始化配置管理器，加载INI文件
 *
 * @param config_file 配置文件路径
 * @return 0 成功，-1 失败
 */
int config_init(const char *config_file);

/**
 * @brief 销毁配置管理器，释放资源
 */
void config_destroy(void);

/**
 * @brief 重新加载配置文件
 *
 * 重新解析配置文件，对比变更项并触发注册的回调函数。
 *
 * @return 0 成功，-1 失败
 */
int config_reload(void);

/**
 * @brief 获取字符串配置值
 *
 * @param section 配置段名
 * @param key 配置键名
 * @param default_val 默认值（未找到时返回）
 * @return 配置值字符串，或 default_val
 */
const char *config_get_string(const char *section, const char *key, const char *default_val);

/**
 * @brief 获取整数配置值
 *
 * @param section 配置段名
 * @param key 配置键名
 * @param default_val 默认值（未找到或解析失败时返回）
 * @return 整数值，或 default_val
 */
int config_get_int(const char *section, const char *key, int default_val);

/**
 * @brief 获取浮点配置值
 *
 * @param section 配置段名
 * @param key 配置键名
 * @param default_val 默认值（未找到或解析失败时返回）
 * @return 浮点值，或 default_val
 */
double config_get_float(const char *section, const char *key, double default_val);

/**
 * @brief 获取布尔配置值
 *
 * 支持以下格式：
 * - true/false（不区分大小写）
 * - yes/no（不区分大小写）
 * - 1/0
 *
 * @param section 配置段名
 * @param key 配置键名
 * @param default_val 默认值（未找到或解析失败时返回）
 * @return 布尔值，或 default_val
 */
bool config_get_bool(const char *section, const char *key, bool default_val);

/**
 * @brief 注册配置变更回调函数
 *
 * 当配置文件重新加载且配置项发生变更时，将调用注册的回调函数。
 *
 * @param callback 回调函数指针
 * @param user_data 用户数据指针，将传递给回调函数
 * @return 0 成功，-1 失败（回调数组已满）
 */
int config_register_callback(config_change_callback_t callback, void *user_data);

/**
 * @brief 启动配置文件监控线程（inotify热加载）
 *
 * 使用 Linux inotify API 监控配置文件变更。
 * 当文件被修改时，自动调用 config_reload() 重新加载。
 *
 * @return 0 成功，-1 失败
 */
int config_start_watch(void);

/**
 * @brief 停止配置文件监控
 */
void config_stop_watch(void);

/**
 * @brief 获取当前配置文件的绝对路径
 *
 * @return 配置文件路径字符串，未初始化时返回NULL
 */
const char *config_get_file_path(void);

#endif /* __EDGE_GATEWAY_CONFIG_MANAGER_H__ */

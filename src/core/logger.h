/*
 * @file logger.h
 * @brief 日志系统头文件
 * @author Industrial Edge Gateway Team
 * @version 1.0.0
 * @date 2024
 *
 * 提供线程安全的日志记录功能，支持多级别日志输出到文件和终端。
 */

#ifndef __EDGE_GATEWAY_LOGGER_H__
#define __EDGE_GATEWAY_LOGGER_H__

#include "common.h"

/**
 * @brief 初始化日志系统
 *
 * @param level 日志级别，低于此级别的日志将被忽略
 * @param log_file 日志文件路径，为NULL则只输出到stderr
 * @return 0 成功，-1 失败
 */
int logger_init(log_level_t level, const char *log_file);

/**
 * @brief 关闭日志系统，释放资源
 */
void logger_destroy(void);

/**
 * @brief 设置日志级别
 *
 * @param level 新的日志级别
 */
void logger_set_level(log_level_t level);

/**
 * @brief 获取当前日志级别
 *
 * @return 当前日志级别
 */
log_level_t logger_get_level(void);

/**
 * @brief 核心日志函数（通常通过宏调用）
 *
 * @param level 日志级别
 * @param file 源文件名
 * @param line 行号
 * @param fmt 格式化字符串
 * @param ... 可变参数
 */
void logger_log(log_level_t level, const char *file, int line, const char *fmt, ...);

/* 日志宏 - 便捷接口 */
#define LOG_D(fmt, ...) logger_log(LOG_LEVEL_DEBUG, __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define LOG_I(fmt, ...) logger_log(LOG_LEVEL_INFO,  __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define LOG_W(fmt, ...) logger_log(LOG_LEVEL_WARN,  __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define LOG_E(fmt, ...) logger_log(LOG_LEVEL_ERROR, __FILE__, __LINE__, fmt, ##__VA_ARGS__)

#endif /* __EDGE_GATEWAY_LOGGER_H__ */

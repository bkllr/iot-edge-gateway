/*
 * @file logger.c
 * @brief 日志系统实现
 * @author Industrial Edge Gateway Team
 * @version 1.0.0
 * @date 2024
 *
 * 线程安全的日志系统实现，支持同时输出到终端和文件。
 * 使用 pthread_mutex 保护文件写入操作，使用 localtime_r 获取线程安全的时间。
 */

#include "logger.h"
#include <stdarg.h>
#include <libgen.h>

/* 日志级别名称字符串 */
static const char *g_level_names[] = {
    "DEBUG",
    "INFO ",
    "WARN ",
    "ERROR",
    "NONE "
};

/* 日志管理器结构体 */
typedef struct {
    log_level_t level;          /* 当前日志级别 */
    FILE *fp;                   /* 日志文件指针 */
    pthread_mutex_t lock;       /* 互斥锁，保护文件写入 */
    int initialized;            /* 初始化标志 */
} logger_t;

/* 全局日志管理器实例 */
static logger_t g_logger = {
    .level = LOG_LEVEL_INFO,
    .fp = NULL,
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .initialized = 0
};

/**
 * @brief 获取日志级别名称
 *
 * @param level 日志级别
 * @return 级别名称字符串
 */
static const char *logger_level_name(log_level_t level)
{
    if (level >= LOG_LEVEL_DEBUG && level <= LOG_LEVEL_NONE) {
        return g_level_names[level];
    }
    return "UNKNOWN";
}

/**
 * @brief 获取当前时间的格式化字符串
 *
 * @param buf 输出缓冲区
 * @param size 缓冲区大小
 */
static void logger_get_timestamp(char *buf, size_t size)
{
    time_t now;
    struct tm tm_info;

    time(&now);
    localtime_r(&now, &tm_info);

    strftime(buf, size, "%Y-%m-%d %H:%M:%S", &tm_info);
}

/**
 * @brief 从完整路径中提取文件名
 *
 * @param path 完整文件路径
 * @return 文件名指针
 */
static const char *logger_get_filename(const char *path)
{
    const char *filename = strrchr(path, '/');
    if (filename != NULL) {
        return filename + 1;
    }
    return path;
}

int logger_init(log_level_t level, const char *log_file)
{
    pthread_mutex_lock(&g_logger.lock);

    /* 如果已经初始化，先销毁 */
    if (g_logger.initialized) {
        pthread_mutex_unlock(&g_logger.lock);
        logger_destroy();
        pthread_mutex_lock(&g_logger.lock);
    }

    g_logger.level = level;
    g_logger.fp = NULL;

    /* 如果指定了日志文件，尝试打开 */
    if (log_file != NULL && strlen(log_file) > 0) {
        g_logger.fp = fopen(log_file, "a");
        if (g_logger.fp == NULL) {
            pthread_mutex_unlock(&g_logger.lock);
            fprintf(stderr, "[ERROR] Failed to open log file '%s': %s\n",
                    log_file, strerror(errno));
            return -1;
        }
        /* 设置行缓冲，提高性能 */
        setvbuf(g_logger.fp, NULL, _IOLBF, 0);
    }

    g_logger.initialized = 1;
    pthread_mutex_unlock(&g_logger.lock);

    return 0;
}

void logger_destroy(void)
{
    pthread_mutex_lock(&g_logger.lock);

    if (!g_logger.initialized) {
        pthread_mutex_unlock(&g_logger.lock);
        return;
    }

    /* 关闭日志文件 */
    if (g_logger.fp != NULL) {
        fclose(g_logger.fp);
        g_logger.fp = NULL;
    }

    g_logger.initialized = 0;
    g_logger.level = LOG_LEVEL_INFO;

    pthread_mutex_unlock(&g_logger.lock);
}

void logger_set_level(log_level_t level)
{
    pthread_mutex_lock(&g_logger.lock);
    g_logger.level = level;
    pthread_mutex_unlock(&g_logger.lock);
}

log_level_t logger_get_level(void)
{
    log_level_t level;
    pthread_mutex_lock(&g_logger.lock);
    level = g_logger.level;
    pthread_mutex_unlock(&g_logger.lock);
    return level;
}

void logger_log(log_level_t level, const char *file, int line, const char *fmt, ...)
{
    va_list args;
    char timestamp[32];
    const char *filename;
    char buf[2048];
    int len;

    /* 检查日志级别 */
    pthread_mutex_lock(&g_logger.lock);
    if (!g_logger.initialized || level < g_logger.level) {
        pthread_mutex_unlock(&g_logger.lock);
        return;
    }
    pthread_mutex_unlock(&g_logger.lock);

    /* 获取时间戳和文件名 */
    logger_get_timestamp(timestamp, sizeof(timestamp));
    filename = logger_get_filename(file);

    /* 格式化日志前缀 */
    len = snprintf(buf, sizeof(buf), "[%s] [%s] [%s:%d] ",
                   timestamp, logger_level_name(level), filename, line);

    /* 格式化用户消息 */
    va_start(args, fmt);
    vsnprintf(buf + len, sizeof(buf) - len, fmt, args);
    va_end(args);

    /* 确保字符串以换行符结尾 */
    len = strlen(buf);
    if (len > 0 && (size_t)len < sizeof(buf) - 1 && buf[len - 1] != '\n') {
        buf[len] = '\n';
        buf[len + 1] = '\0';
    }

    /* 加锁写入 */
    pthread_mutex_lock(&g_logger.lock);

    /* 输出到 stderr */
    fprintf(stderr, "%s", buf);
    fflush(stderr);

    /* 输出到文件 */
    if (g_logger.fp != NULL) {
        fprintf(g_logger.fp, "%s", buf);
        /* 由于设置了行缓冲，fflush 可选，但为确保及时写入仍调用 */
        fflush(g_logger.fp);
    }

    pthread_mutex_unlock(&g_logger.lock);
}

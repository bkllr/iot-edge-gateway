/*
 * @file config_manager.c
 * @brief 配置管理器实现
 * @author Industrial Edge Gateway Team
 * @version 1.0.0
 * @date 2024
 *
 * 实现INI格式配置文件的解析、查询和热加载功能。
 * - 自行实现INI解析器，不依赖第三方库
 * - 使用 inotify API 实现配置文件热加载
 * - 线程安全，使用互斥锁保护配置数据访问
 */

#include "config_manager.h"
#include <sys/inotify.h>
#include <sys/select.h>
#include <sys/time.h>
#include <ctype.h>
#include <linux/limits.h>

/* 单个配置项结构 */
typedef struct {
    char section[CONFIG_MAX_SECTION_LEN];
    char key[CONFIG_MAX_KEY_LEN];
    char value[CONFIG_MAX_VALUE_LEN];
} config_item_t;

/* 配置管理器结构 */
typedef struct {
    config_item_t items[CONFIG_MAX_ITEMS];      /* 配置项数组 */
    int count;                                   /* 当前配置项数量 */
    char config_file[CONFIG_MAX_FILE_LEN];       /* 配置文件路径 */
    pthread_mutex_t lock;                        /* 互斥锁 */
    pthread_t watch_thread;                      /* 监控线程 */
    volatile int watching;                       /* 监控标志 */
    int inotify_fd;                              /* inotify 文件描述符 */
    int watch_fd;                                /* watch 文件描述符 */
    config_change_callback_t callbacks[CONFIG_MAX_CALLBACKS];  /* 回调函数数组 */
    void *callback_data[CONFIG_MAX_CALLBACKS];   /* 回调用户数据 */
    int callback_count;                          /* 回调函数数量 */
} config_manager_t;

/* 全局配置管理器实例 */
static config_manager_t g_config = {
    .count = 0,
    .config_file = {0},
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .watching = 0,
    .inotify_fd = -1,
    .watch_fd = -1,
    .callback_count = 0
};

/* 内部函数声明 */
static int config_parse_file(const char *filename);
static void config_trim(char *str);
static int config_find_item(const char *section, const char *key);
static void config_notify_change(const char *section, const char *key, const char *value);
static void *config_watch_thread(void *arg);

/**
 * @brief 去除字符串首尾空白字符
 *
 * @param str 输入字符串（原地修改）
 */
static void config_trim(char *str)
{
    char *start = str;
    char *end;

    if (str == NULL || *str == '\0') {
        return;
    }

    /* 跳过开头的空白字符 */
    while (isspace((unsigned char)*start)) {
        start++;
    }

    /* 如果全是空白 */
    if (*start == '\0') {
        *str = '\0';
        return;
    }

    /* 找到字符串末尾 */
    end = start + strlen(start) - 1;
    while (end > start && isspace((unsigned char)*end)) {
        end--;
    }

    /* 添加结束符 */
    end[1] = '\0';

    /* 如果不是原地，需要移动 */
    if (start != str) {
        memmove(str, start, strlen(start) + 1);
    }
}

/**
 * @brief 查找配置项索引
 *
 * @param section 配置段名
 * @param key 配置键名
 * @return 配置项索引，未找到返回 -1
 */
static int config_find_item(const char *section, const char *key)
{
    int i;

    for (i = 0; i < g_config.count; i++) {
        if (strcasecmp(g_config.items[i].section, section) == 0 &&
            strcasecmp(g_config.items[i].key, key) == 0) {
            return i;
        }
    }

    return -1;
}

/**
 * @brief 添加或更新配置项
 *
 * @param section 配置段名
 * @param key 配置键名
 * @param value 配置值
 * @return 0 成功，-1 失败
 */
static int config_set_item(const char *section, const char *key, const char *value)
{
    int idx;

    /* 查找是否已存在 */
    idx = config_find_item(section, key);
    if (idx >= 0) {
        /* 更新现有项 */
        snprintf(g_config.items[idx].value, CONFIG_MAX_VALUE_LEN, "%s", value);
    } else {
        /* 添加新项 */
        if (g_config.count >= CONFIG_MAX_ITEMS) {
            return -1;  /* 配置项已满 */
        }

        idx = g_config.count;
        snprintf(g_config.items[idx].section, CONFIG_MAX_SECTION_LEN, "%s", section);

        snprintf(g_config.items[idx].key, CONFIG_MAX_KEY_LEN, "%s", key);

        snprintf(g_config.items[idx].value, CONFIG_MAX_VALUE_LEN, "%s", value);

        g_config.count++;
    }

    return 0;
}

/**
 * @brief 解析INI配置文件
 *
 * @param filename 配置文件路径
 * @return 0 成功，-1 失败
 */
static int config_parse_file(const char *filename)
{
    FILE *fp;
    char line[512];
    char current_section[CONFIG_MAX_SECTION_LEN] = "";
    char key[CONFIG_MAX_KEY_LEN];
    char value[CONFIG_MAX_VALUE_LEN];
    char *p;
    int line_num = 0;

    fp = fopen(filename, "r");
    if (fp == NULL) {
        return -1;
    }

    while (fgets(line, sizeof(line), fp) != NULL) {
        line_num++;

        /* 去除换行符 */
        p = strchr(line, '\n');
        if (p != NULL) {
            *p = '\0';
        }
        p = strchr(line, '\r');
        if (p != NULL) {
            *p = '\0';
        }

        /* 去除首尾空白 */
        config_trim(line);

        /* 跳过空行 */
        if (line[0] == '\0') {
            continue;
        }

        /* 跳过注释行（# 或 ; 开头） */
        if (line[0] == '#' || line[0] == ';') {
            continue;
        }

        /* 解析 [section] */
        if (line[0] == '[') {
            p = strchr(line, ']');
            if (p != NULL) {
                *p = '\0';
                strncpy(current_section, line + 1, CONFIG_MAX_SECTION_LEN - 1);
                current_section[CONFIG_MAX_SECTION_LEN - 1] = '\0';
                config_trim(current_section);
            }
            continue;
        }

        /* 解析 key = value */
        p = strchr(line, '=');
        if (p != NULL) {
            *p = '\0';
            strncpy(key, line, CONFIG_MAX_KEY_LEN - 1);
            key[CONFIG_MAX_KEY_LEN - 1] = '\0';
            config_trim(key);

            strncpy(value, p + 1, CONFIG_MAX_VALUE_LEN - 1);
            value[CONFIG_MAX_VALUE_LEN - 1] = '\0';
            config_trim(value);

            /* 添加到配置 */
            if (strlen(key) > 0) {
                config_set_item(current_section, key, value);
            }
        }
    }

    fclose(fp);
    return 0;
}

/**
 * @brief 触发配置变更回调
 *
 * @param section 配置段名
 * @param key 配置键名
 * @param value 配置值
 */
static void config_notify_change(const char *section, const char *key, const char *value)
{
    int i;

    for (i = 0; i < g_config.callback_count; i++) {
        if (g_config.callbacks[i] != NULL) {
            g_config.callbacks[i](section, key, value, g_config.callback_data[i]);
        }
    }
}

/**
 * @brief 配置文件监控线程
 *
 * 使用 inotify 监控配置文件变更，当文件被修改时重新加载配置。
 *
 * @param arg 线程参数（未使用）
 * @return NULL
 */
static void *config_watch_thread(void *arg)
{
    char buf[sizeof(struct inotify_event) + NAME_MAX + 1];
    ssize_t len;
    fd_set fds;
    struct timeval tv;
    int ret;

    (void)arg;

    while (g_config.watching) {
        FD_ZERO(&fds);
        FD_SET(g_config.inotify_fd, &fds);

        /* 设置超时，以便定期检查 watching 标志 */
        tv.tv_sec = 0;
        tv.tv_usec = 500000;  /* 500ms */

        ret = select(g_config.inotify_fd + 1, &fds, NULL, NULL, &tv);
        if (ret < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        if (ret == 0) {
            /* 超时，继续循环检查 watching */
            continue;
        }

        /* 读取 inotify 事件 */
        len = read(g_config.inotify_fd, buf, sizeof(buf));
        if (len < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        /* 处理事件 */
        if (len > 0) {
            /* 简单处理：只要收到事件就重新加载 */
            /* 实际应该解析事件结构 */
            config_reload();
        }
    }

    return NULL;
}

int config_init(const char *config_file)
{
    if (config_file == NULL || strlen(config_file) == 0) {
        return -1;
    }

    pthread_mutex_lock(&g_config.lock);

    /* 保存配置文件路径 */
    strncpy(g_config.config_file, config_file, CONFIG_MAX_FILE_LEN - 1);
    g_config.config_file[CONFIG_MAX_FILE_LEN - 1] = '\0';

    /* 清空现有配置 */
    g_config.count = 0;
    memset(g_config.items, 0, sizeof(g_config.items));

    /* 解析配置文件 */
    if (config_parse_file(config_file) != 0) {
        pthread_mutex_unlock(&g_config.lock);
        return -1;
    }

    pthread_mutex_unlock(&g_config.lock);

    return 0;
}

void config_destroy(void)
{
    /* 停止监控线程 */
    config_stop_watch();

    pthread_mutex_lock(&g_config.lock);

    /* 清空配置 */
    g_config.count = 0;
    memset(g_config.items, 0, sizeof(g_config.items));
    g_config.config_file[0] = '\0';

    /* 清空回调 */
    g_config.callback_count = 0;
    memset(g_config.callbacks, 0, sizeof(g_config.callbacks));
    memset(g_config.callback_data, 0, sizeof(g_config.callback_data));

    pthread_mutex_unlock(&g_config.lock);
}

int config_reload(void)
{
    config_item_t old_items[CONFIG_MAX_ITEMS];
    int old_count;
    int i, j;
    int found;


    pthread_mutex_lock(&g_config.lock);

    /* 保存旧配置用于对比 */
    old_count = g_config.count;
    memcpy(old_items, g_config.items, sizeof(old_items));

    /* 清空当前配置 */
    g_config.count = 0;
    memset(g_config.items, 0, sizeof(g_config.items));

    /* 重新解析 */
    if (config_parse_file(g_config.config_file) != 0) {
        /* 恢复旧配置 */
        g_config.count = old_count;
        memcpy(g_config.items, old_items, sizeof(old_items));
        pthread_mutex_unlock(&g_config.lock);
        return -1;
    }

    /* 对比并通知变更 */
    for (i = 0; i < g_config.count; i++) {
        found = 0;
        for (j = 0; j < old_count; j++) {
            if (strcasecmp(g_config.items[i].section, old_items[j].section) == 0 &&
                strcasecmp(g_config.items[i].key, old_items[j].key) == 0) {
                found = 1;
                /* 值发生变化 */
                if (strcmp(g_config.items[i].value, old_items[j].value) != 0) {
                    config_notify_change(g_config.items[i].section,
                                         g_config.items[i].key,
                                         g_config.items[i].value);
                }
                break;
            }
        }
        if (!found) {
            /* 新增配置项 */
            config_notify_change(g_config.items[i].section,
                                 g_config.items[i].key,
                                 g_config.items[i].value);
        }
    }

    pthread_mutex_unlock(&g_config.lock);

    return 0;
}

const char *config_get_string(const char *section, const char *key, const char *default_val)
{
    int idx;
    const char *result = default_val;

    if (section == NULL || key == NULL) {
        return default_val;
    }

    pthread_mutex_lock(&g_config.lock);

    idx = config_find_item(section, key);
    if (idx >= 0) {
        result = g_config.items[idx].value;
    }

    pthread_mutex_unlock(&g_config.lock);

    return result;
}

int config_get_int(const char *section, const char *key, int default_val)
{
    const char *str_val;
    int result;
    char *endptr;

    str_val = config_get_string(section, key, NULL);
    if (str_val == NULL || strlen(str_val) == 0) {
        return default_val;
    }

    result = (int)strtol(str_val, &endptr, 10);
    if (*endptr != '\0') {
        return default_val;
    }

    return result;
}

double config_get_float(const char *section, const char *key, double default_val)
{
    const char *str_val;
    double result;
    char *endptr;

    str_val = config_get_string(section, key, NULL);
    if (str_val == NULL || strlen(str_val) == 0) {
        return default_val;
    }

    result = strtod(str_val, &endptr);
    if (*endptr != '\0') {
        return default_val;
    }

    return result;
}

bool config_get_bool(const char *section, const char *key, bool default_val)
{
    const char *str_val;

    str_val = config_get_string(section, key, NULL);
    if (str_val == NULL || strlen(str_val) == 0) {
        return default_val;
    }

    /* 检查各种 true/yes/1 形式 */
    if (strcasecmp(str_val, "true") == 0 ||
        strcasecmp(str_val, "yes") == 0 ||
        strcmp(str_val, "1") == 0) {
        return true;
    }

    /* 检查各种 false/no/0 形式 */
    if (strcasecmp(str_val, "false") == 0 ||
        strcasecmp(str_val, "no") == 0 ||
        strcmp(str_val, "0") == 0) {
        return false;
    }

    return default_val;
}

int config_register_callback(config_change_callback_t callback, void *user_data)
{
    pthread_mutex_lock(&g_config.lock);

    if (g_config.callback_count >= CONFIG_MAX_CALLBACKS) {
        pthread_mutex_unlock(&g_config.lock);
        return -1;
    }

    g_config.callbacks[g_config.callback_count] = callback;
    g_config.callback_data[g_config.callback_count] = user_data;
    g_config.callback_count++;

    pthread_mutex_unlock(&g_config.lock);

    return 0;
}

int config_start_watch(void)
{
    pthread_mutex_lock(&g_config.lock);

    /* 已经在监控中 */
    if (g_config.watching) {
        pthread_mutex_unlock(&g_config.lock);
        return 0;
    }

    /* 检查配置文件路径 */
    if (g_config.config_file[0] == '\0') {
        pthread_mutex_unlock(&g_config.lock);
        return -1;
    }

    /* 初始化 inotify */
    g_config.inotify_fd = inotify_init();
    if (g_config.inotify_fd < 0) {
        pthread_mutex_unlock(&g_config.lock);
        return -1;
    }

    /* 添加监控 */
    g_config.watch_fd = inotify_add_watch(g_config.inotify_fd,
                                           g_config.config_file,
                                           IN_MODIFY);
    if (g_config.watch_fd < 0) {
        close(g_config.inotify_fd);
        g_config.inotify_fd = -1;
        pthread_mutex_unlock(&g_config.lock);
        return -1;
    }

    /* 启动监控线程 */
    g_config.watching = 1;
    if (pthread_create(&g_config.watch_thread, NULL, config_watch_thread, NULL) != 0) {
        inotify_rm_watch(g_config.inotify_fd, g_config.watch_fd);
        close(g_config.inotify_fd);
        g_config.inotify_fd = -1;
        g_config.watch_fd = -1;
        g_config.watching = 0;
        pthread_mutex_unlock(&g_config.lock);
        return -1;
    }

    pthread_mutex_unlock(&g_config.lock);

    return 0;
}

void config_stop_watch(void)
{
    pthread_mutex_lock(&g_config.lock);

    if (!g_config.watching) {
        pthread_mutex_unlock(&g_config.lock);
        return;
    }

    /* 停止监控标志 */
    g_config.watching = 0;

    pthread_mutex_unlock(&g_config.lock);

    /* 等待线程结束 */
    pthread_join(g_config.watch_thread, NULL);

    /* 清理 inotify 资源 */
    if (g_config.watch_fd >= 0) {
        inotify_rm_watch(g_config.inotify_fd, g_config.watch_fd);
        g_config.watch_fd = -1;
    }

    if (g_config.inotify_fd >= 0) {
        close(g_config.inotify_fd);
        g_config.inotify_fd = -1;
    }
}

/**
 * @brief 获取当前配置文件的绝对路径
 */
const char *config_get_file_path(void)
{
    if (g_config.config_file[0] == '\0') {
        return NULL;
    }
    return g_config.config_file;
}

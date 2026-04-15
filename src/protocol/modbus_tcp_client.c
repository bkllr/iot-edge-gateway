#include "modbus_tcp_client.h"
#include "data_model.h"
#include "config_manager.h"
#include "logger.h"

/* 检查是否可以使用 libmodbus */
#if __has_include(<modbus/modbus.h>)
    #include <modbus/modbus.h>
    #define HAS_LIBMODBUS 1
#else
    #define HAS_LIBMODBUS 0
    /* 定义 modbus_t 为 void 以避免编译错误 */
    typedef void modbus_t;
#endif

#define TCP_CLIENT_REG_BASE  0x0200  /* TCP客户端数据在data_model中的基地址 */

typedef struct {
    modbus_t *ctx;
    pthread_t thread;
    pthread_mutex_t ctx_lock;
    volatile int running;
    volatile int connected;
    /* 配置 */
    bool enable;
    char remote_host[64];
    int remote_port;
    int slave_id;
    int read_start_addr;
    int read_count;
    int poll_interval_ms;
    int timeout_ms;
    int reconnect_interval_ms;
    /* 统计 */
    int success_count;
    int error_count;
} tcp_client_t;

static tcp_client_t g_tcp_client;

/* 内部函数：连接远程服务器 */
static int tcp_client_connect(void)
{
#if HAS_LIBMODBUS
    if (g_tcp_client.ctx == NULL) {
        return -1;
    }

    if (modbus_connect(g_tcp_client.ctx) == -1) {
        LOG_W("Modbus TCP client failed to connect to %s:%d - %s",
              g_tcp_client.remote_host, g_tcp_client.remote_port,
              modbus_strerror(errno));
        g_tcp_client.connected = 0;
        return -1;
    }

    LOG_I("Modbus TCP client connected to %s:%d (slave_id=%d)",
          g_tcp_client.remote_host, g_tcp_client.remote_port,
          g_tcp_client.slave_id);
    g_tcp_client.connected = 1;
    return 0;
#else
    LOG_W("libmodbus not available, cannot connect");
    return -1;
#endif
}

/* 内部函数：断开连接 */
static void tcp_client_disconnect(void)
{
#if HAS_LIBMODBUS
    if (g_tcp_client.ctx != NULL) {
        modbus_close(g_tcp_client.ctx);
    }
#endif
    g_tcp_client.connected = 0;
}

/* 轮询线程函数 */
static void *tcp_client_thread(void *arg)
{
    uint16_t tab_reg[256];
    int rc;
    int consecutive_errors = 0;
    int current_reconnect_interval;

    EG_UNUSED(arg);

    LOG_I("Modbus TCP client thread started");

#if !HAS_LIBMODBUS
    LOG_W("libmodbus not available, TCP client running in dummy mode");
#endif

    /* 初始重连间隔 */
    current_reconnect_interval = g_tcp_client.reconnect_interval_ms;

    /* 首先尝试连接 */
    if (tcp_client_connect() != 0) {
        LOG_W("Modbus TCP client initial connection failed, will retry...");
    }

    while (g_tcp_client.running) {
        if (!g_tcp_client.connected) {
            /* 未连接状态：等待后重试 */
            usleep(current_reconnect_interval * 1000);
            
            if (tcp_client_connect() == 0) {
                /* 连接成功，重置重连间隔和错误计数 */
                current_reconnect_interval = g_tcp_client.reconnect_interval_ms;
                consecutive_errors = 0;
            } else {
                /* 连接失败，指数退避（上限30秒） */
                current_reconnect_interval = EG_MIN(current_reconnect_interval * 2, 30000);
            }
            continue;
        }

#if HAS_LIBMODBUS
        /* 已连接状态：读取寄存器 */
        pthread_mutex_lock(&g_tcp_client.ctx_lock);
        rc = modbus_read_registers(g_tcp_client.ctx,
                                   g_tcp_client.read_start_addr,
                                   g_tcp_client.read_count,
                                   tab_reg);
        pthread_mutex_unlock(&g_tcp_client.ctx_lock);

        if (rc == -1) {
            LOG_W("Modbus TCP client read failed: %s", modbus_strerror(errno));
            g_tcp_client.error_count++;
            consecutive_errors++;

            /* 连续失败3次，标记为断开 */
            if (consecutive_errors >= 3) {
                LOG_E("Modbus TCP client consecutive errors reached limit, disconnecting");
                tcp_client_disconnect();
                consecutive_errors = 0;
            }
        } else {
            /* 读取成功，写入data_model */
            data_model_write_holding_registers(TCP_CLIENT_REG_BASE,
                                               g_tcp_client.read_count,
                                               tab_reg);
            g_tcp_client.success_count++;
            consecutive_errors = 0;
        }
#else
        /* 无 libmodbus，模拟数据 */
        for (int i = 0; i < g_tcp_client.read_count && i < 256; i++) {
            tab_reg[i] = (uint16_t)(i * 10);
        }
        data_model_write_holding_registers(TCP_CLIENT_REG_BASE,
                                           g_tcp_client.read_count,
                                           tab_reg);
        g_tcp_client.success_count++;
#endif

        /* 轮询间隔 */
        usleep(g_tcp_client.poll_interval_ms * 1000);
    }

    LOG_I("Modbus TCP client thread stopped");
    return NULL;
}

int modbus_tcp_client_init(void)
{
    memset(&g_tcp_client, 0, sizeof(g_tcp_client));

    /* 读取配置 */
    g_tcp_client.enable = config_get_bool("modbus_tcp_client", "enable", false);
    
    if (!g_tcp_client.enable) {
        LOG_I("Modbus TCP client disabled");
        return EG_OK;
    }

    /* 读取其他配置项 */
    const char *host = config_get_string("modbus_tcp_client", "remote_host", "127.0.0.1");
    strncpy(g_tcp_client.remote_host, host, sizeof(g_tcp_client.remote_host) - 1);
    g_tcp_client.remote_host[sizeof(g_tcp_client.remote_host) - 1] = '\0';

    g_tcp_client.remote_port = config_get_int("modbus_tcp_client", "remote_port", 502);
    g_tcp_client.slave_id = config_get_int("modbus_tcp_client", "slave_id", 1);
    g_tcp_client.read_start_addr = config_get_int("modbus_tcp_client", "read_start_addr", 0);
    g_tcp_client.read_count = config_get_int("modbus_tcp_client", "read_count", 10);
    g_tcp_client.poll_interval_ms = config_get_int("modbus_tcp_client", "poll_interval_ms", 2000);
    g_tcp_client.timeout_ms = config_get_int("modbus_tcp_client", "timeout_ms", 1000);
    g_tcp_client.reconnect_interval_ms = config_get_int("modbus_tcp_client", "reconnect_interval_ms", 5000);

    /* 限制读取数量，防止缓冲区溢出 */
    if (g_tcp_client.read_count > 256) {
        LOG_W("Modbus TCP client read_count too large, limiting to 256");
        g_tcp_client.read_count = 256;
    }

    /* 创建modbus上下文 */
#if HAS_LIBMODBUS
    g_tcp_client.ctx = modbus_new_tcp(g_tcp_client.remote_host, g_tcp_client.remote_port);
    if (g_tcp_client.ctx == NULL) {
        LOG_E("Failed to create Modbus TCP context");
        return EG_ERR_GENERAL;
    }

    /* 设置超时 */
    struct timeval tv;
    tv.tv_sec = g_tcp_client.timeout_ms / 1000;
    tv.tv_usec = (g_tcp_client.timeout_ms % 1000) * 1000;
    modbus_set_response_timeout(g_tcp_client.ctx, tv.tv_sec, tv.tv_usec);

    /* 设置从站ID */
    modbus_set_slave(g_tcp_client.ctx, g_tcp_client.slave_id);
#else
    g_tcp_client.ctx = NULL;
    LOG_W("libmodbus not available, TCP client will run in dummy mode");
#endif

    /* 初始化互斥锁 */
    pthread_mutex_init(&g_tcp_client.ctx_lock, NULL);

    g_tcp_client.running = 0;
    g_tcp_client.connected = 0;

    LOG_I("Modbus TCP client initialized (host=%s, port=%d, slave=%d)",
          g_tcp_client.remote_host, g_tcp_client.remote_port, g_tcp_client.slave_id);

    return EG_OK;
}

int modbus_tcp_client_start(void)
{
    if (!g_tcp_client.enable) {
        return EG_OK;
    }

    if (g_tcp_client.running) {
        return EG_OK;
    }

    g_tcp_client.running = 1;

    if (pthread_create(&g_tcp_client.thread, NULL, tcp_client_thread, NULL) != 0) {
        LOG_E("Failed to create Modbus TCP client thread");
        g_tcp_client.running = 0;
        return EG_ERR_GENERAL;
    }

    return EG_OK;
}

void modbus_tcp_client_stop(void)
{
    if (!g_tcp_client.enable) {
        return;
    }

    g_tcp_client.running = 0;

    if (g_tcp_client.thread) {
        pthread_join(g_tcp_client.thread, NULL);
        g_tcp_client.thread = 0;
    }

    if (g_tcp_client.ctx) {
#if HAS_LIBMODBUS
        modbus_close(g_tcp_client.ctx);
        modbus_free(g_tcp_client.ctx);
#endif
        g_tcp_client.ctx = NULL;
    }

    pthread_mutex_destroy(&g_tcp_client.ctx_lock);

    LOG_I("Modbus TCP client stopped (success=%d, errors=%d)",
          g_tcp_client.success_count, g_tcp_client.error_count);
}

bool modbus_tcp_client_is_connected(void)
{
    return g_tcp_client.connected ? true : false;
}

int modbus_tcp_client_write_registers(int start_addr, int count, const uint16_t *values)
{
#if HAS_LIBMODBUS
    int rc;

    if (!g_tcp_client.enable) {
        return EG_ERR_NOT_INIT;
    }

    if (!g_tcp_client.connected || g_tcp_client.ctx == NULL) {
        return EG_ERR_CONNECT;
    }

    if (values == NULL || count <= 0 || count > 256) {
        return EG_ERR_INVALID_PARAM;
    }

    pthread_mutex_lock(&g_tcp_client.ctx_lock);
    rc = modbus_write_registers(g_tcp_client.ctx, start_addr, count, values);
    pthread_mutex_unlock(&g_tcp_client.ctx_lock);

    if (rc == -1) {
        LOG_W("Modbus TCP client write failed: %s", modbus_strerror(errno));
        return EG_ERR_IO;
    }

    return EG_OK;
#else
    LOG_W("libmodbus not available, cannot write registers");
    return EG_ERR_NOT_INIT;
#endif
}

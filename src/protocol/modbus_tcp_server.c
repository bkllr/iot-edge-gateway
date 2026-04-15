#include "modbus_tcp_server.h"
#include "data_model.h"
#include "config_manager.h"
#include "logger.h"

/* 检查是否可以使用 libmodbus */
#if __has_include(<modbus/modbus.h>)
    #include <modbus/modbus.h>
    #include <sys/select.h>
    #include <netinet/in.h>
    #define HAS_LIBMODBUS 1
#else
    #define HAS_LIBMODBUS 0
#endif

#if !HAS_LIBMODBUS

/* 空实现：当没有 libmodbus 时 */
int modbus_tcp_server_init(void)
{
    LOG_W("Modbus TCP server disabled (libmodbus not available)");
    return EG_OK;
}

int modbus_tcp_server_start(void)
{
    return EG_OK;
}

void modbus_tcp_server_stop(void)
{
}

int modbus_tcp_server_get_connections(void)
{
    return 0;
}

#else /* HAS_LIBMODBUS */

#define MAX_TCP_CLIENTS 5

typedef struct {
    modbus_t *ctx;
    modbus_mapping_t *mapping;
    int server_socket;
    int client_sockets[MAX_TCP_CLIENTS];
    int client_count;
    pthread_t thread;
    volatile int running;
    char ip[64];
    int port;
    int max_connections;
} tcp_server_t;

static tcp_server_t g_server;

/* 内部函数：将 data_model 数据同步到 modbus_mapping */
static void sync_data_model_to_mapping(void)
{
    if (g_server.mapping == NULL) {
        return;
    }

    /* 同步保持寄存器 */
    data_model_read_holding_registers(0, REG_HOLDING_COUNT, g_server.mapping->tab_registers);

    /* 同步输入寄存器 */
    data_model_read_input_registers(0, REG_INPUT_COUNT, g_server.mapping->tab_input_registers);

    /* 同步线圈 */
    data_model_read_coils(0, REG_COIL_COUNT, g_server.mapping->tab_bits);

    /* 同步离散输入 */
    data_model_read_discrete_inputs(0, REG_DISCRETE_COUNT, g_server.mapping->tab_input_bits);
}

/* 内部函数：将 modbus_mapping 数据同步回 data_model */
static void sync_mapping_to_data_model(void)
{
    if (g_server.mapping == NULL) {
        return;
    }

    /* 同步保持寄存器（上位机可能写入） */
    data_model_write_holding_registers(0, REG_HOLDING_COUNT, g_server.mapping->tab_registers);

    /* 同步线圈（上位机可能写入） */
    data_model_write_coils(0, REG_COIL_COUNT, g_server.mapping->tab_bits);
}

/* 内部函数：关闭客户端连接 */
static void close_client_socket(int idx)
{
    if (idx < 0 || idx >= MAX_TCP_CLIENTS) {
        return;
    }

    if (g_server.client_sockets[idx] != -1) {
        close(g_server.client_sockets[idx]);
        LOG_I("Modbus TCP client disconnected, socket: %d", g_server.client_sockets[idx]);
        g_server.client_sockets[idx] = -1;
        g_server.client_count--;
    }
}

/* 内部函数：添加新客户端连接 */
static int add_client_socket(int sock)
{
    int i;

    if (g_server.client_count >= MAX_TCP_CLIENTS) {
        LOG_W("Modbus TCP max clients reached, rejecting new connection");
        close(sock);
        return -1;
    }

    for (i = 0; i < MAX_TCP_CLIENTS; i++) {
        if (g_server.client_sockets[i] == -1) {
            g_server.client_sockets[i] = sock;
            g_server.client_count++;
            LOG_I("Modbus TCP client connected, socket: %d, total: %d", sock, g_server.client_count);
            return 0;
        }
    }

    close(sock);
    return -1;
}

/* TCP 服务端线程 */
static void *tcp_server_thread(void *arg)
{
    fd_set readfds;
    struct timeval tv;
    int max_fd, i, rc;
    uint8_t query[MODBUS_TCP_MAX_ADU_LENGTH];

    EG_UNUSED(arg);

    /* 开始监听 */
    g_server.server_socket = modbus_tcp_listen(g_server.ctx, g_server.max_connections);
    if (g_server.server_socket == -1) {
        LOG_E("Modbus TCP listen failed: %s", modbus_strerror(errno));
        return NULL;
    }

    LOG_I("Modbus TCP server listening on %s:%d", g_server.ip, g_server.port);

    while (g_server.running) {
        FD_ZERO(&readfds);
        FD_SET(g_server.server_socket, &readfds);
        max_fd = g_server.server_socket;

        /* 将所有客户端套接字加入 fd_set */
        for (i = 0; i < MAX_TCP_CLIENTS; i++) {
            if (g_server.client_sockets[i] != -1) {
                FD_SET(g_server.client_sockets[i], &readfds);
                if (g_server.client_sockets[i] > max_fd) {
                    max_fd = g_server.client_sockets[i];
                }
            }
        }

        /* 设置超时 1 秒 */
        tv.tv_sec = 1;
        tv.tv_usec = 0;

        rc = select(max_fd + 1, &readfds, NULL, NULL, &tv);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            LOG_E("Modbus TCP select error: %s", strerror(errno));
            break;
        }

        if (rc == 0) {
            /* 超时，继续循环检查 running 标志 */
            continue;
        }

        /* 检查是否有新连接 */
        if (FD_ISSET(g_server.server_socket, &readfds)) {
            int new_sock = modbus_tcp_accept(g_server.ctx, &g_server.server_socket);
            if (new_sock != -1) {
                if (add_client_socket(new_sock) != 0) {
                    LOG_W("Failed to add new Modbus TCP client");
                }
            }
        }

        /* 检查客户端套接字 */
        for (i = 0; i < MAX_TCP_CLIENTS; i++) {
            if (g_server.client_sockets[i] == -1) {
                continue;
            }

            if (FD_ISSET(g_server.client_sockets[i], &readfds)) {
                /* 同步 data_model 到 mapping */
                sync_data_model_to_mapping();

                /* 设置当前套接字 */
                modbus_set_socket(g_server.ctx, g_server.client_sockets[i]);

                /* 接收请求 */
                rc = modbus_receive(g_server.ctx, query);
                if (rc > 0) {
                    /* 发送响应 */
                    modbus_reply(g_server.ctx, query, rc, g_server.mapping);

                    /* 将可能被写入的数据同步回 data_model */
                    sync_mapping_to_data_model();
                } else if (rc == -1) {
                    /* 客户端断开或错误 */
                    LOG_I("Modbus TCP client socket %d error or disconnected", g_server.client_sockets[i]);
                    close_client_socket(i);
                }
            }
        }
    }

    LOG_I("Modbus TCP server thread exiting");
    return NULL;
}

int modbus_tcp_server_init(void)
{
    const char *ip;

    memset(&g_server, 0, sizeof(g_server));

    /* 从配置读取参数 */
    ip = config_get_string("modbus_tcp", "ip", "0.0.0.0");
    strncpy(g_server.ip, ip, sizeof(g_server.ip) - 1);
    g_server.ip[sizeof(g_server.ip) - 1] = '\0';

    g_server.port = config_get_int("modbus_tcp", "port", 502);
    g_server.max_connections = config_get_int("modbus_tcp", "max_connections", 5);

    /* 初始化客户端套接字数组 */
    for (int i = 0; i < MAX_TCP_CLIENTS; i++) {
        g_server.client_sockets[i] = -1;
    }

    /* 创建 Modbus TCP 上下文 */
    g_server.ctx = modbus_new_tcp(g_server.ip, g_server.port);
    if (g_server.ctx == NULL) {
        LOG_E("Failed to create Modbus TCP context: %s", modbus_strerror(errno));
        return EG_ERR_GENERAL;
    }

    /* 创建 Modbus 映射 */
    g_server.mapping = modbus_mapping_new(REG_COIL_COUNT, REG_DISCRETE_COUNT,
                                          REG_HOLDING_COUNT, REG_INPUT_COUNT);
    if (g_server.mapping == NULL) {
        LOG_E("Failed to create Modbus mapping: %s", modbus_strerror(errno));
        modbus_free(g_server.ctx);
        g_server.ctx = NULL;
        return EG_ERR_NOMEM;
    }

    g_server.server_socket = -1;
    g_server.client_count = 0;
    g_server.running = 0;

    LOG_I("Modbus TCP server initialized: %s:%d, max_connections=%d",
          g_server.ip, g_server.port, g_server.max_connections);

    return EG_OK;
}

int modbus_tcp_server_start(void)
{
    int ret;

    if (g_server.running) {
        LOG_W("Modbus TCP server already running");
        return EG_ERR_BUSY;
    }

    if (g_server.ctx == NULL) {
        LOG_E("Modbus TCP server not initialized");
        return EG_ERR_NOT_INIT;
    }

    g_server.running = 1;

    ret = pthread_create(&g_server.thread, NULL, tcp_server_thread, NULL);
    if (ret != 0) {
        LOG_E("Failed to create Modbus TCP server thread: %s", strerror(ret));
        g_server.running = 0;
        return EG_ERR_GENERAL;
    }

    LOG_I("Modbus TCP server started");
    return EG_OK;
}

void modbus_tcp_server_stop(void)
{
    int i;

    if (!g_server.running && g_server.ctx == NULL && g_server.mapping == NULL) {
        return;  /* 完全未初始化，直接返回 */
    }

    if (g_server.running) {
        LOG_I("Stopping Modbus TCP server...");
        g_server.running = 0;
        pthread_join(g_server.thread, NULL);
    }

    /* 关闭所有客户端连接 */
    for (i = 0; i < MAX_TCP_CLIENTS; i++) {
        if (g_server.client_sockets[i] != -1) {
            close(g_server.client_sockets[i]);
            g_server.client_sockets[i] = -1;
        }
    }
    g_server.client_count = 0;

    /* 关闭服务器套接字 */
    if (g_server.server_socket != -1) {
        close(g_server.server_socket);
        g_server.server_socket = -1;
    }

    /* 释放 Modbus 资源 */
    if (g_server.mapping != NULL) {
        modbus_mapping_free(g_server.mapping);
        g_server.mapping = NULL;
    }

    if (g_server.ctx != NULL) {
        modbus_free(g_server.ctx);
        g_server.ctx = NULL;
    }

    LOG_I("Modbus TCP server stopped");
}

int modbus_tcp_server_get_connections(void)
{
    return g_server.client_count;
}

#endif /* HAS_LIBMODBUS */

/*
 * @file main.c
 * @brief 边缘网关主程序
 * @author Industrial Edge Gateway Team
 * @version 1.0.0
 * @date 2024
 *
 * 主程序负责初始化所有模块、管理线程生命周期、
 * 处理信号和命令行参数。
 */

#include "common.h"
#include "logger.h"
#include "config_manager.h"
#include "data_model.h"
#include "sensor_driver.h"
#ifdef USE_DHT11
#include "dht11_driver.h"
#else
#include "i2c_driver.h"
#include "spi_driver.h"
#endif
#include "modbus_tcp_server.h"
#include "modbus_tcp_client.h"
#include "modbus_rtu_master.h"
#include "protocol_converter.h"
#include "mqtt_client.h"
#include "opcua_server.h"
#include "ota_manager.h"
#include "web_server.h"
#include <signal.h>
#include <getopt.h>
#include <sys/stat.h>

/* 定义 common.h 中声明的全局运行标志 */
volatile int g_running = 1;

static const char *g_config_file = "./config/gateway.ini";
static int g_daemon_mode = 0;

/* 版本信息输出 */
static void print_version(void)
{
    printf("%s v%s\n", EG_PROJECT_NAME, EG_VERSION_STRING);
    printf("Industrial Edge Gateway - A multi-protocol IoT gateway\n");
}

/* 帮助信息输出 */
static void print_usage(const char *prog_name)
{
    printf("Usage: %s [options]\n", prog_name);
    printf("\nOptions:\n");
    printf("  -c <path>  Specify configuration file path (default: ./config/gateway.ini)\n");
    printf("  -d         Run as daemon\n");
    printf("  -v         Print version information and exit\n");
    printf("  -h         Print this help message and exit\n");
}

/* 信号处理函数 */
static void signal_handler(int signo)
{
    if (signo == SIGINT || signo == SIGTERM) {
        LOG_I("Received signal %d, shutting down...", signo);
        g_running = 0;
    }
}

/* 命令行参数解析 */
static void parse_args(int argc, char *argv[])
{
    int opt;
    
    while ((opt = getopt(argc, argv, "c:dvh")) != -1) {
        switch (opt) {
            case 'c':
                g_config_file = optarg;
                break;
            case 'd':
                g_daemon_mode = 1;
                break;
            case 'v':
                print_version();
                exit(EXIT_SUCCESS);
            case 'h':
            default:
                print_usage(argv[0]);
                exit(opt == 'h' ? EXIT_SUCCESS : EXIT_FAILURE);
        }
    }
}

/* 守护进程化 */
static void daemonize(void)
{
    pid_t pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS);  /* 父进程退出 */
    
    setsid();
    
    /* 再次fork，确保脱离终端 */
    pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS);
    
    umask(0);
    if (chdir("/") < 0) {
        /* ignore error in daemonize */
    }
    
    /* 关闭标准文件描述符 */
    close(STDIN_FILENO);
    close(STDOUT_FILENO);
    close(STDERR_FILENO);
}

int main(int argc, char *argv[])
{
    int ret;
    
    /* 1. 解析命令行参数 */
    parse_args(argc, argv);
    
    /* 2. 守护进程模式 */
    if (g_daemon_mode) {
        daemonize();
    }
    
    /* 3. 注册信号处理 */
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    signal(SIGPIPE, SIG_IGN);  /* 忽略SIGPIPE，防止写入已关闭的socket导致崩溃 */
    
    /* 4. 初始化配置管理器（最先初始化，其他模块依赖配置） */
    ret = config_init(g_config_file);
    if (ret != EG_OK) {
        fprintf(stderr, "Failed to load config: %s\n", g_config_file);
        return EXIT_FAILURE;
    }
    
    /* 5. 初始化日志系统 */
    {
        const char *level_str = config_get_string("general", "log_level", "info");
        const char *log_file = config_get_string("general", "log_file", NULL);
        log_level_t level = LOG_LEVEL_INFO;
        
        if (strcmp(level_str, "debug") == 0) level = LOG_LEVEL_DEBUG;
        else if (strcmp(level_str, "info") == 0) level = LOG_LEVEL_INFO;
        else if (strcmp(level_str, "warn") == 0) level = LOG_LEVEL_WARN;
        else if (strcmp(level_str, "error") == 0) level = LOG_LEVEL_ERROR;
        
        /* 如果log_file为空字符串，视为NULL */
        if (log_file && strlen(log_file) == 0) log_file = NULL;
        
        logger_init(level, log_file);
    }
    
    LOG_I("========================================");
    LOG_I("%s v%s starting...", EG_PROJECT_NAME, EG_VERSION_STRING);
    LOG_I("Config file: %s", g_config_file);
    LOG_I("========================================");
    
    /* 6. 初始化数据模型 */
    ret = data_model_init();
    if (ret != EG_OK) {
        LOG_E("Failed to initialize data model");
        goto cleanup;
    }
    
    /* 7. 初始化并启动传感器驱动 */
#ifdef USE_DHT11
    sensor_register_driver(dht11_get_driver());
#else
    sensor_register_driver(i2c_get_driver());
    sensor_register_driver(spi_get_driver());
#endif
    ret = sensor_init_all();
    if (ret != EG_OK) {
        LOG_E("Failed to initialize sensor drivers");
        goto cleanup;
    }
    {
        int poll_ms = config_get_int("sensor", "poll_interval_ms", 1000);
        sensor_collector_start(poll_ms);
        LOG_I("Sensor collector started (interval: %dms)", poll_ms);
    }
    
    /* 8. 初始化并启动 Modbus TCP 服务端 */
    ret = modbus_tcp_server_init();
    if (ret != EG_OK) {
        LOG_W("Failed to initialize Modbus TCP server, skipping...");
    } else {
        modbus_tcp_server_start();
        LOG_I("Modbus TCP server started");
    }
    
    /* 9. 初始化并启动 Modbus TCP 客户端 */
    ret = modbus_tcp_client_init();
    if (ret != EG_OK) {
        LOG_W("Modbus TCP client not available, skipping...");
    } else {
        modbus_tcp_client_start();
        LOG_I("Modbus TCP client started");
    }
    
    /* 10. 初始化并启动 Modbus RTU 主站 */
    ret = modbus_rtu_master_init();
    if (ret != EG_OK) {
        LOG_W("Failed to initialize Modbus RTU master, skipping...");
    } else {
        modbus_rtu_master_start();
        LOG_I("Modbus RTU master started");
    }
    
    /* 11. 初始化并启动协议转换引擎 */
    ret = protocol_converter_init();
    if (ret != EG_OK) {
        LOG_W("Failed to initialize protocol converter, skipping...");
    } else {
        protocol_converter_start();
        LOG_I("Protocol converter started");
    }
    
    /* 12. 初始化并启动 MQTT 客户端 */
    ret = mqtt_client_init();
    if (ret != EG_OK) {
        LOG_W("Failed to initialize MQTT client, skipping...");
    } else {
        mqtt_client_start();
        LOG_I("MQTT client started");
    }

    /* 13. 初始化并启动 OPC UA 服务端 */
    ret = opcua_server_init();
    if (ret != EG_OK) {
        LOG_W("Failed to initialize OPC UA server, skipping...");
    } else {
        opcua_server_start();
        LOG_I("OPC UA server started");
    }

    /* 14. 初始化 OTA 管理器 */
    ret = ota_manager_init();
    if (ret != EG_OK) {
        LOG_W("Failed to initialize OTA manager, skipping...");
    } else {
        LOG_I("OTA manager initialized");
    }

    /* 15. 初始化并启动 Web 服务器 */
    ret = web_server_init();
    if (ret != EG_OK) {
        LOG_W("Failed to initialize Web server, skipping...");
    } else {
        web_server_start();
        LOG_I("Web server started");
    }

    /* 16. 启动配置文件热加载监控 */
    config_start_watch();
    LOG_I("Config hot-reload watcher started");
    
    LOG_I("========================================");
    LOG_I("All modules initialized, gateway running");
    LOG_I("Press Ctrl+C to stop");
    LOG_I("========================================");
    
    /* 14. 主循环：等待退出信号 */
    while (g_running) {
        sleep(1);
    }
    
    LOG_I("Shutting down...");

cleanup:
    /* 17. 按初始化的逆序停止并清理所有模块 */
    config_stop_watch();
    LOG_I("Config watcher stopped");

    web_server_stop();
    LOG_I("Web server stopped");

    ota_manager_destroy();
    LOG_I("OTA manager stopped");

    opcua_server_stop();
    LOG_I("OPC UA server stopped");

    mqtt_client_stop();
    LOG_I("MQTT client stopped");
    
    protocol_converter_stop();
    LOG_I("Protocol converter stopped");
    
    modbus_rtu_master_stop();
    LOG_I("Modbus RTU master stopped");
    
    modbus_tcp_client_stop();
    LOG_I("Modbus TCP client stopped");
    
    modbus_tcp_server_stop();
    LOG_I("Modbus TCP server stopped");
    
    sensor_collector_stop();
    sensor_close_all();
    LOG_I("Sensor drivers stopped");
    
    data_model_destroy();
    LOG_I("Data model destroyed");
    
    LOG_I("%s stopped gracefully", EG_PROJECT_NAME);
    
    logger_destroy();
    config_destroy();
    
    return EXIT_SUCCESS;
}

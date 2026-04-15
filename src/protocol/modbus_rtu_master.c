#include "modbus_rtu_master.h"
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

#define MAX_RTU_SLAVES 16
#define MAX_RETRY 3

typedef struct {
    modbus_t *ctx;
    rtu_slave_t slaves[MAX_RTU_SLAVES];
    int slave_count;
    pthread_t thread;
    pthread_mutex_t ctx_lock;  /* 保护modbus上下文的互斥锁 */
    volatile int running;
    int poll_interval_ms;
    bool simulate_mode;
    /* 串口配置 */
    char device[64];
    int baudrate;
    int data_bits;
    char parity;
    int stop_bits;
} rtu_master_t;

static rtu_master_t g_rtu_master;

/* 解析从站地址字符串（逗号分隔如 "1,2,3"） */
static int parse_slave_addresses(const char *addr_str, rtu_slave_t *slaves, int max_slaves)
{
    if (!addr_str || !slaves || max_slaves <= 0) {
        return 0;
    }

    char *str = strdup(addr_str);
    if (!str) {
        return 0;
    }

    int count = 0;
    char *token = strtok(str, ",");
    while (token && count < max_slaves) {
        int addr = atoi(token);
        if (addr > 0 && addr <= 247) {  /* Modbus有效地址范围 */
            slaves[count].slave_addr = addr;
            slaves[count].error_count = 0;
            slaves[count].success_count = 0;
            count++;
        }
        token = strtok(NULL, ",");
    }

    free(str);
    return count;
}

/* 生成模拟数据 */
static void generate_simulate_data(uint16_t *data, int count, int slave_addr)
{
    srand((unsigned int)time(NULL) + slave_addr);
    for (int i = 0; i < count; i++) {
        /* 生成 0-1000 的随机值 */
        data[i] = (uint16_t)(rand() % 1001);
    }
}

/* RTU主站轮询线程 */
static void *rtu_master_thread(void *arg)
{
    EG_UNUSED(arg);

    uint16_t tab_reg[256];
#if HAS_LIBMODBUS
    int read_start_addr = g_rtu_master.slaves[0].read_start_addr;
#endif
    int read_count = g_rtu_master.slaves[0].read_count;

    LOG_I("RTU master polling thread started, slave_count=%d, interval=%dms",
          g_rtu_master.slave_count, g_rtu_master.poll_interval_ms);

    while (g_rtu_master.running) {
        for (int i = 0; i < g_rtu_master.slave_count; i++) {
            rtu_slave_t *slave = &g_rtu_master.slaves[i];
            int slave_addr = slave->slave_addr;

            if (g_rtu_master.simulate_mode) {
                /* 模拟模式：生成随机数据 */
                generate_simulate_data(tab_reg, read_count, slave_addr);
                slave->success_count++;
                LOG_D("RTU slave %d (simulated): generated %d registers",
                      slave_addr, read_count);
            } else {
#if HAS_LIBMODBUS
                /* 真实模式：通过Modbus读取 */
                int retry = 0;
                int rc = -1;

                while (retry < MAX_RETRY && rc < 0) {
                    pthread_mutex_lock(&g_rtu_master.ctx_lock);
                    modbus_set_slave(g_rtu_master.ctx, slave_addr);
                    rc = modbus_read_registers(g_rtu_master.ctx, read_start_addr,
                                               read_count, tab_reg);
                    pthread_mutex_unlock(&g_rtu_master.ctx_lock);

                    if (rc < 0) {
                        retry++;
                        LOG_W("RTU slave %d read failed (retry %d/%d): %s",
                              slave_addr, retry, MAX_RETRY,
                              modbus_strerror(errno));
                        usleep(100000);  /* 100ms后重试 */
                    }
                }

                if (rc < 0) {
                    slave->error_count++;
                    LOG_E("RTU slave %d read failed after %d retries",
                          slave_addr, MAX_RETRY);
                    continue;
                } else {
                    slave->success_count++;
                    LOG_D("RTU slave %d: read %d registers", slave_addr, rc);
                }
#else
                /* 无 libmodbus，强制使用模拟模式 */
                generate_simulate_data(tab_reg, read_count, slave_addr);
                slave->success_count++;
                LOG_D("RTU slave %d (no libmodbus, simulated): generated %d registers",
                      slave_addr, read_count);
#endif
            }

            /* 将读取的数据写入 data_model */
            /* 地址 = REG_ADDR_RTU_BASE + (slave_index * 16) + offset */
            uint16_t base_addr = REG_ADDR_RTU_BASE + (i * 16);
            int write_count = (read_count < 16) ? read_count : 16;

            int ret = data_model_write_holding_registers(base_addr, write_count, tab_reg);
            if (ret != 0) {
                LOG_W("Failed to write RTU slave %d data to data_model", slave_addr);
            }
        }

        /* 轮询间隔 */
        usleep(g_rtu_master.poll_interval_ms * 1000);
    }

    LOG_I("RTU master polling thread stopped");
    return NULL;
}

int modbus_rtu_master_init(void)
{
    memset(&g_rtu_master, 0, sizeof(g_rtu_master));

    /* 从配置读取串口参数 */
    const char *device = config_get_string("modbus_rtu", "device", "/dev/ttyUSB0");
    int baudrate = config_get_int("modbus_rtu", "baudrate", 9600);
    int data_bits = config_get_int("modbus_rtu", "data_bits", 8);
    const char *parity_str = config_get_string("modbus_rtu", "parity", "N");
    int stop_bits = config_get_int("modbus_rtu", "stop_bits", 1);

    /* 读取从站地址列表 */
    const char *slave_addrs = config_get_string("modbus_rtu", "slave_addresses", "1");
    int read_start_addr = config_get_int("modbus_rtu", "read_start_addr", 0);
    int read_count = config_get_int("modbus_rtu", "read_count", 10);
    int poll_interval_ms = config_get_int("modbus_rtu", "poll_interval_ms", 2000);
    bool simulate = config_get_bool("modbus_rtu", "simulate", true);

    /* 保存配置 */
    strncpy(g_rtu_master.device, device, sizeof(g_rtu_master.device) - 1);
    g_rtu_master.baudrate = baudrate;
    g_rtu_master.data_bits = data_bits;
    g_rtu_master.parity = parity_str[0];
    g_rtu_master.stop_bits = stop_bits;
    g_rtu_master.poll_interval_ms = poll_interval_ms;
    g_rtu_master.simulate_mode = simulate;

    /* 解析从站地址 */
    g_rtu_master.slave_count = parse_slave_addresses(slave_addrs,
                                                      g_rtu_master.slaves,
                                                      MAX_RTU_SLAVES);
    if (g_rtu_master.slave_count <= 0) {
        LOG_W("No valid RTU slave addresses configured, using default: 1");
        g_rtu_master.slaves[0].slave_addr = 1;
        g_rtu_master.slaves[0].error_count = 0;
        g_rtu_master.slaves[0].success_count = 0;
        g_rtu_master.slave_count = 1;
    }

    /* 设置读取参数 */
    for (int i = 0; i < g_rtu_master.slave_count; i++) {
        g_rtu_master.slaves[i].read_start_addr = read_start_addr;
        g_rtu_master.slaves[i].read_count = read_count;
    }

    /* 初始化互斥锁 */
    pthread_mutex_init(&g_rtu_master.ctx_lock, NULL);

    /* 如果不是模拟模式，创建modbus上下文并连接 */
    if (!g_rtu_master.simulate_mode) {
#if HAS_LIBMODBUS
        g_rtu_master.ctx = modbus_new_rtu(device, baudrate, parity_str[0],
                                          data_bits, stop_bits);
        if (!g_rtu_master.ctx) {
            LOG_W("Failed to create RTU context: %s, switching to simulate mode",
                  modbus_strerror(errno));
            g_rtu_master.simulate_mode = true;
        } else {
            /* 设置响应超时 500ms */
            struct timeval tv;
            tv.tv_sec = 0;
            tv.tv_usec = 500000;
            modbus_set_response_timeout(g_rtu_master.ctx, tv.tv_sec, tv.tv_usec);

            /* 连接串口 */
            if (modbus_connect(g_rtu_master.ctx) == -1) {
                LOG_W("Failed to connect RTU device %s: %s, switching to simulate mode",
                      device, modbus_strerror(errno));
                modbus_free(g_rtu_master.ctx);
                g_rtu_master.ctx = NULL;
                g_rtu_master.simulate_mode = true;
            } else {
                LOG_I("RTU master connected to %s (%d,%d,%c,%d)",
                      device, baudrate, data_bits, parity_str[0], stop_bits);
            }
        }
#else
        LOG_W("libmodbus not available, switching to simulate mode");
        g_rtu_master.simulate_mode = true;
#endif
    }

    if (g_rtu_master.simulate_mode) {
        LOG_I("RTU master running in SIMULATE mode with %d slaves",
              g_rtu_master.slave_count);
    }

    g_rtu_master.running = 0;
    return 0;
}

int modbus_rtu_master_start(void)
{
    if (g_rtu_master.running) {
        LOG_W("RTU master already running");
        return -1;
    }

    g_rtu_master.running = 1;

    int ret = pthread_create(&g_rtu_master.thread, NULL, rtu_master_thread, NULL);
    if (ret != 0) {
        LOG_E("Failed to create RTU master thread: %s", strerror(ret));
        g_rtu_master.running = 0;
        return -1;
    }

    LOG_I("RTU master started successfully");
    return 0;
}

void modbus_rtu_master_stop(void)
{
    if (!g_rtu_master.running) {
        return;
    }

    g_rtu_master.running = 0;

    /* 等待线程结束 */
    pthread_join(g_rtu_master.thread, NULL);

    /* 关闭modbus连接 */
#if HAS_LIBMODBUS
    if (!g_rtu_master.simulate_mode && g_rtu_master.ctx) {
        modbus_close(g_rtu_master.ctx);
        modbus_free(g_rtu_master.ctx);
        g_rtu_master.ctx = NULL;
    }
#endif

    /* 销毁互斥锁 */
    pthread_mutex_destroy(&g_rtu_master.ctx_lock);

    LOG_I("RTU master stopped");
}

int modbus_rtu_master_get_slave_count(void)
{
    return g_rtu_master.slave_count;
}

int modbus_rtu_master_write_registers(int slave_addr, int start_addr, int count, const uint16_t *values)
{
    if (slave_addr <= 0 || slave_addr > 247 || count <= 0 || !values) {
        return EG_ERR_INVALID_PARAM;
    }

    /* 查找从站索引 */
    int slave_idx = -1;
    for (int i = 0; i < g_rtu_master.slave_count; i++) {
        if (g_rtu_master.slaves[i].slave_addr == slave_addr) {
            slave_idx = i;
            break;
        }
    }

    if (slave_idx < 0) {
        LOG_W("RTU slave %d not found", slave_addr);
        return EG_ERR_NOT_FOUND;
    }

    if (g_rtu_master.simulate_mode) {
        /* 模拟模式：直接写入 data_model */
        uint16_t base_addr = REG_ADDR_RTU_BASE + (slave_idx * 16) + start_addr;
        int ret = data_model_write_holding_registers(base_addr, count, values);
        if (ret == 0) {
            LOG_I("RTU slave %d (simulated): wrote %d registers at addr %d",
                  slave_addr, count, start_addr);
        }
        return ret;
    } else {
#if HAS_LIBMODBUS
        /* 真实模式：通过Modbus写入 */
        pthread_mutex_lock(&g_rtu_master.ctx_lock);
        modbus_set_slave(g_rtu_master.ctx, slave_addr);
        int rc = modbus_write_registers(g_rtu_master.ctx, start_addr, count, values);
        pthread_mutex_unlock(&g_rtu_master.ctx_lock);

        if (rc < 0) {
            LOG_E("RTU slave %d write failed: %s", slave_addr, modbus_strerror(errno));
            return EG_ERR_IO;
        }

        LOG_I("RTU slave %d: wrote %d registers at addr %d", slave_addr, count, start_addr);
        return 0;
#else
        LOG_E("libmodbus not available, cannot write to RTU slave %d", slave_addr);
        return EG_ERR_NOT_INIT;
#endif
    }
}

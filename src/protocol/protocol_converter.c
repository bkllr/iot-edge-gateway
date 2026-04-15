#include "protocol_converter.h"
#include "data_model.h"
#include "config_manager.h"
#include "modbus_rtu_master.h"
#include "logger.h"

typedef struct {
    pthread_t thread;
    volatile int running;
    bool enable;
    /* 地址映射配置 */
    uint16_t rtu_base_addr;     /* RTU数据在data_model中的基地址（默认256=0x0100） */
    uint16_t tcp_base_addr;     /* TCP映射目标基地址（默认512=0x0200） */
    uint16_t reg_count;         /* 映射寄存器数量（默认256） */
    int sync_interval_ms;       /* 同步间隔（默认500ms） */
    /* 统计 */
    converter_stats_t stats;
    pthread_mutex_t stats_lock;
    /* TCP写入检测：用于TCP->RTU方向 */
    uint16_t tcp_write_shadow[256];  /* TCP区域的影子副本，用于检测上位机写入 */
} converter_ctx_t;

static converter_ctx_t g_converter;

/* 转换线程函数 */
static void *converter_thread(void *arg)
{
    uint16_t current_tcp[256];
    uint16_t rtu_data[256];
    int i;
    
    EG_UNUSED(arg);
    
    while (g_converter.running) {
        /* A. RTU -> TCP 方向（从RTU区域复制到TCP区域） */
        if (data_model_read_holding_registers(g_converter.rtu_base_addr, 
                                               g_converter.reg_count, 
                                               rtu_data) == EG_OK) {
            if (data_model_write_holding_registers(g_converter.tcp_base_addr, 
                                                    g_converter.reg_count, 
                                                    rtu_data) == EG_OK) {
                pthread_mutex_lock(&g_converter.stats_lock);
                g_converter.stats.rtu_to_tcp_count++;
                pthread_mutex_unlock(&g_converter.stats_lock);
                LOG_D("RTU->TCP: copied %d regs from 0x%04X to 0x%04X",
                      g_converter.reg_count, g_converter.rtu_base_addr, 
                      g_converter.tcp_base_addr);
            } else {
                pthread_mutex_lock(&g_converter.stats_lock);
                g_converter.stats.error_count++;
                pthread_mutex_unlock(&g_converter.stats_lock);
                LOG_E("RTU->TCP: failed to write to TCP area");
            }
        } else {
            pthread_mutex_lock(&g_converter.stats_lock);
            g_converter.stats.error_count++;
            pthread_mutex_unlock(&g_converter.stats_lock);
            LOG_E("RTU->TCP: failed to read from RTU area");
        }
        
        /* B. TCP -> RTU 方向（检测上位机对TCP区域的写入，转发到RTU从站） */
        if (data_model_read_holding_registers(g_converter.tcp_base_addr, 
                                               g_converter.reg_count, 
                                               current_tcp) == EG_OK) {
            /* 对比当前值与影子副本，找出变化的寄存器 */
            for (i = 0; i < g_converter.reg_count; i++) {
                if (current_tcp[i] != g_converter.tcp_write_shadow[i]) {
                    /* 计算对应的RTU从站地址和寄存器偏移 */
                    /* 假设RTU基地址对应的从站地址为1，寄存器地址从0开始 */
                    int slave_addr = 1;
                    int reg_offset = i;
                    uint16_t value = current_tcp[i];
                    
                    /* 调用modbus_rtu_master_write_registers下发 */
                    if (modbus_rtu_master_write_registers(slave_addr, 
                                                           reg_offset, 
                                                           1, 
                                                           &value) == EG_OK) {
                        pthread_mutex_lock(&g_converter.stats_lock);
                        g_converter.stats.tcp_to_rtu_count++;
                        pthread_mutex_unlock(&g_converter.stats_lock);
                        LOG_I("TCP->RTU forwarding: tcp_addr=0x%04X, value=%u -> slave=%d, reg=%d",
                              g_converter.tcp_base_addr + i, value, slave_addr, reg_offset);
                    } else {
                        pthread_mutex_lock(&g_converter.stats_lock);
                        g_converter.stats.error_count++;
                        pthread_mutex_unlock(&g_converter.stats_lock);
                        LOG_E("TCP->RTU forwarding failed: tcp_addr=0x%04X, slave=%d, reg=%d",
                              g_converter.tcp_base_addr + i, slave_addr, reg_offset);
                    }
                }
            }
            /* 更新影子副本 */
            memcpy(g_converter.tcp_write_shadow, current_tcp, 
                   g_converter.reg_count * sizeof(uint16_t));
        } else {
            pthread_mutex_lock(&g_converter.stats_lock);
            g_converter.stats.error_count++;
            pthread_mutex_unlock(&g_converter.stats_lock);
            LOG_E("TCP->RTU: failed to read from TCP area");
        }
        
        /* 更新最后转换时间 */
        pthread_mutex_lock(&g_converter.stats_lock);
        g_converter.stats.last_convert_time = time(NULL);
        pthread_mutex_unlock(&g_converter.stats_lock);
        
        /* 休眠等待下一次同步 */
        usleep(g_converter.sync_interval_ms * 1000);
    }
    
    return NULL;
}

int protocol_converter_init(void)
{
    /* 从config读取[converter]段配置 */
    g_converter.enable = config_get_bool("converter", "enable", true);
    g_converter.rtu_base_addr = (uint16_t)config_get_int("converter", "rtu_base_addr", 256);
    g_converter.tcp_base_addr = (uint16_t)config_get_int("converter", "tcp_base_addr", 512);
    g_converter.reg_count = (uint16_t)config_get_int("converter", "reg_count", 256);
    g_converter.sync_interval_ms = config_get_int("converter", "sync_interval_ms", 500);
    
    /* 如果enable=false，记录日志并返回成功 */
    if (!g_converter.enable) {
        LOG_I("Protocol converter disabled");
        return EG_OK;
    }
    
    /* 限制reg_count不超过数组大小 */
    if (g_converter.reg_count > 256) {
        LOG_W("Protocol converter: reg_count %d exceeds max 256, using 256", 
              g_converter.reg_count);
        g_converter.reg_count = 256;
    }
    
    /* 初始化统计信息 */
    memset(&g_converter.stats, 0, sizeof(g_converter.stats));
    
    /* 初始化互斥锁 */
    if (pthread_mutex_init(&g_converter.stats_lock, NULL) != 0) {
        LOG_E("Protocol converter: failed to init stats_lock");
        return EG_ERR_GENERAL;
    }
    
    /* 初始化TCP写入影子副本为0 */
    memset(g_converter.tcp_write_shadow, 0, sizeof(g_converter.tcp_write_shadow));
    
    g_converter.running = 0;
    
    LOG_I("Protocol converter initialized: RTU[0x%04X] <-> TCP[0x%04X], count=%d, interval=%dms",
          g_converter.rtu_base_addr, g_converter.tcp_base_addr, 
          g_converter.reg_count, g_converter.sync_interval_ms);
    
    return EG_OK;
}

int protocol_converter_start(void)
{
    if (!g_converter.enable) {
        LOG_I("Protocol converter is disabled, not starting");
        return EG_OK;
    }
    
    if (g_converter.running) {
        LOG_W("Protocol converter already running");
        return EG_OK;
    }
    
    g_converter.running = 1;
    
    if (pthread_create(&g_converter.thread, NULL, converter_thread, NULL) != 0) {
        LOG_E("Protocol converter: failed to create thread");
        g_converter.running = 0;
        return EG_ERR_GENERAL;
    }
    
    LOG_I("Protocol converter started");
    return EG_OK;
}

void protocol_converter_stop(void)
{
    if (!g_converter.running) {
        return;
    }
    
    g_converter.running = 0;
    pthread_join(g_converter.thread, NULL);
    
    pthread_mutex_destroy(&g_converter.stats_lock);
    
    LOG_I("Protocol converter stopped");
}

void protocol_converter_get_stats(converter_stats_t *stats)
{
    if (stats == NULL) {
        return;
    }
    
    pthread_mutex_lock(&g_converter.stats_lock);
    memcpy(stats, &g_converter.stats, sizeof(converter_stats_t));
    pthread_mutex_unlock(&g_converter.stats_lock);
}

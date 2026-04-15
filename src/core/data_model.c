#include "data_model.h"
#include "logger.h"

/* 单例模式：静态全局变量 */
static data_model_t g_data_model;
static int g_initialized = 0;

/* 初始化数据模型 */
int data_model_init(void)
{
    int ret;

    if (g_initialized) {
        LOG_I("Data model already initialized");
        return EG_OK;
    }

    /* 清零所有寄存器 */
    memset(&g_data_model, 0, sizeof(g_data_model));

    /* 初始化读写锁 */
    ret = pthread_rwlock_init(&g_data_model.holding_lock, NULL);
    if (ret != 0) {
        LOG_E("Failed to init holding_lock: %s", strerror(ret));
        return EG_ERR_GENERAL;
    }

    ret = pthread_rwlock_init(&g_data_model.input_lock, NULL);
    if (ret != 0) {
        LOG_E("Failed to init input_lock: %s", strerror(ret));
        pthread_rwlock_destroy(&g_data_model.holding_lock);
        return EG_ERR_GENERAL;
    }

    ret = pthread_rwlock_init(&g_data_model.coil_lock, NULL);
    if (ret != 0) {
        LOG_E("Failed to init coil_lock: %s", strerror(ret));
        pthread_rwlock_destroy(&g_data_model.holding_lock);
        pthread_rwlock_destroy(&g_data_model.input_lock);
        return EG_ERR_GENERAL;
    }

    ret = pthread_rwlock_init(&g_data_model.discrete_lock, NULL);
    if (ret != 0) {
        LOG_E("Failed to init discrete_lock: %s", strerror(ret));
        pthread_rwlock_destroy(&g_data_model.holding_lock);
        pthread_rwlock_destroy(&g_data_model.input_lock);
        pthread_rwlock_destroy(&g_data_model.coil_lock);
        return EG_ERR_GENERAL;
    }

    g_initialized = 1;
    LOG_I("Data model initialized successfully");
    return EG_OK;
}

/* 销毁数据模型 */
void data_model_destroy(void)
{
    if (!g_initialized) {
        return;
    }

    pthread_rwlock_destroy(&g_data_model.holding_lock);
    pthread_rwlock_destroy(&g_data_model.input_lock);
    pthread_rwlock_destroy(&g_data_model.coil_lock);
    pthread_rwlock_destroy(&g_data_model.discrete_lock);

    g_initialized = 0;
    LOG_I("Data model destroyed");
}

/* 获取数据模型实例（单例） */
data_model_t *data_model_get_instance(void)
{
    if (!g_initialized) {
        LOG_E("Data model not initialized");
        return NULL;
    }
    return &g_data_model;
}

/* 保持寄存器读操作 */
int data_model_read_holding_registers(uint16_t addr, uint16_t count, uint16_t *dest)
{
    if (!g_initialized) {
        LOG_E("Data model not initialized");
        return EG_ERR_NOT_INIT;
    }

    if (dest == NULL || count == 0) {
        LOG_E("Invalid parameters: dest=%p, count=%u", (void *)dest, count);
        return EG_ERR_INVALID_PARAM;
    }

    if ((uint32_t)addr + count > REG_HOLDING_COUNT) {
        LOG_E("Address out of range: addr=%u, count=%u, max=%d",
              addr, count, REG_HOLDING_COUNT);
        return EG_ERR_INVALID_PARAM;
    }

    pthread_rwlock_rdlock(&g_data_model.holding_lock);
    memcpy(dest, &g_data_model.holding_registers[addr], count * sizeof(uint16_t));
    pthread_rwlock_unlock(&g_data_model.holding_lock);

    return EG_OK;
}

/* 保持寄存器写操作 */
int data_model_write_holding_registers(uint16_t addr, uint16_t count, const uint16_t *src)
{
    if (!g_initialized) {
        LOG_E("Data model not initialized");
        return EG_ERR_NOT_INIT;
    }

    if (src == NULL || count == 0) {
        LOG_E("Invalid parameters: src=%p, count=%u", (void *)src, count);
        return EG_ERR_INVALID_PARAM;
    }

    if ((uint32_t)addr + count > REG_HOLDING_COUNT) {
        LOG_E("Address out of range: addr=%u, count=%u, max=%d",
              addr, count, REG_HOLDING_COUNT);
        return EG_ERR_INVALID_PARAM;
    }

    pthread_rwlock_wrlock(&g_data_model.holding_lock);
    memcpy(&g_data_model.holding_registers[addr], src, count * sizeof(uint16_t));
    pthread_rwlock_unlock(&g_data_model.holding_lock);

    LOG_D("Written %u holding registers from addr 0x%04X", count, addr);
    return EG_OK;
}

/* 输入寄存器读操作 */
int data_model_read_input_registers(uint16_t addr, uint16_t count, uint16_t *dest)
{
    if (!g_initialized) {
        LOG_E("Data model not initialized");
        return EG_ERR_NOT_INIT;
    }

    if (dest == NULL || count == 0) {
        LOG_E("Invalid parameters: dest=%p, count=%u", (void *)dest, count);
        return EG_ERR_INVALID_PARAM;
    }

    if ((uint32_t)addr + count > REG_INPUT_COUNT) {
        LOG_E("Address out of range: addr=%u, count=%u, max=%d",
              addr, count, REG_INPUT_COUNT);
        return EG_ERR_INVALID_PARAM;
    }

    pthread_rwlock_rdlock(&g_data_model.input_lock);
    memcpy(dest, &g_data_model.input_registers[addr], count * sizeof(uint16_t));
    pthread_rwlock_unlock(&g_data_model.input_lock);

    return EG_OK;
}

/* 输入寄存器写操作 */
int data_model_write_input_registers(uint16_t addr, uint16_t count, const uint16_t *src)
{
    if (!g_initialized) {
        LOG_E("Data model not initialized");
        return EG_ERR_NOT_INIT;
    }

    if (src == NULL || count == 0) {
        LOG_E("Invalid parameters: src=%p, count=%u", (void *)src, count);
        return EG_ERR_INVALID_PARAM;
    }

    if ((uint32_t)addr + count > REG_INPUT_COUNT) {
        LOG_E("Address out of range: addr=%u, count=%u, max=%d",
              addr, count, REG_INPUT_COUNT);
        return EG_ERR_INVALID_PARAM;
    }

    pthread_rwlock_wrlock(&g_data_model.input_lock);
    memcpy(&g_data_model.input_registers[addr], src, count * sizeof(uint16_t));
    pthread_rwlock_unlock(&g_data_model.input_lock);

    LOG_D("Written %u input registers from addr 0x%04X", count, addr);
    return EG_OK;
}

/* 线圈读操作 */
int data_model_read_coils(uint16_t addr, uint16_t count, uint8_t *dest)
{
    if (!g_initialized) {
        LOG_E("Data model not initialized");
        return EG_ERR_NOT_INIT;
    }

    if (dest == NULL || count == 0) {
        LOG_E("Invalid parameters: dest=%p, count=%u", (void *)dest, count);
        return EG_ERR_INVALID_PARAM;
    }

    if ((uint32_t)addr + count > REG_COIL_COUNT) {
        LOG_E("Address out of range: addr=%u, count=%u, max=%d",
              addr, count, REG_COIL_COUNT);
        return EG_ERR_INVALID_PARAM;
    }

    pthread_rwlock_rdlock(&g_data_model.coil_lock);
    memcpy(dest, &g_data_model.coils[addr], count * sizeof(uint8_t));
    pthread_rwlock_unlock(&g_data_model.coil_lock);

    return EG_OK;
}

/* 线圈写操作 */
int data_model_write_coils(uint16_t addr, uint16_t count, const uint8_t *src)
{
    if (!g_initialized) {
        LOG_E("Data model not initialized");
        return EG_ERR_NOT_INIT;
    }

    if (src == NULL || count == 0) {
        LOG_E("Invalid parameters: src=%p, count=%u", (void *)src, count);
        return EG_ERR_INVALID_PARAM;
    }

    if ((uint32_t)addr + count > REG_COIL_COUNT) {
        LOG_E("Address out of range: addr=%u, count=%u, max=%d",
              addr, count, REG_COIL_COUNT);
        return EG_ERR_INVALID_PARAM;
    }

    pthread_rwlock_wrlock(&g_data_model.coil_lock);
    memcpy(&g_data_model.coils[addr], src, count * sizeof(uint8_t));
    pthread_rwlock_unlock(&g_data_model.coil_lock);

    LOG_D("Written %u coils from addr 0x%04X", count, addr);
    return EG_OK;
}

/* 离散输入读操作 */
int data_model_read_discrete_inputs(uint16_t addr, uint16_t count, uint8_t *dest)
{
    if (!g_initialized) {
        LOG_E("Data model not initialized");
        return EG_ERR_NOT_INIT;
    }

    if (dest == NULL || count == 0) {
        LOG_E("Invalid parameters: dest=%p, count=%u", (void *)dest, count);
        return EG_ERR_INVALID_PARAM;
    }

    if ((uint32_t)addr + count > REG_DISCRETE_COUNT) {
        LOG_E("Address out of range: addr=%u, count=%u, max=%d",
              addr, count, REG_DISCRETE_COUNT);
        return EG_ERR_INVALID_PARAM;
    }

    pthread_rwlock_rdlock(&g_data_model.discrete_lock);
    memcpy(dest, &g_data_model.discrete_inputs[addr], count * sizeof(uint8_t));
    pthread_rwlock_unlock(&g_data_model.discrete_lock);

    return EG_OK;
}

/* 离散输入写操作 */
int data_model_write_discrete_inputs(uint16_t addr, uint16_t count, const uint8_t *src)
{
    if (!g_initialized) {
        LOG_E("Data model not initialized");
        return EG_ERR_NOT_INIT;
    }

    if (src == NULL || count == 0) {
        LOG_E("Invalid parameters: src=%p, count=%u", (void *)src, count);
        return EG_ERR_INVALID_PARAM;
    }

    if ((uint32_t)addr + count > REG_DISCRETE_COUNT) {
        LOG_E("Address out of range: addr=%u, count=%u, max=%d",
              addr, count, REG_DISCRETE_COUNT);
        return EG_ERR_INVALID_PARAM;
    }

    pthread_rwlock_wrlock(&g_data_model.discrete_lock);
    memcpy(&g_data_model.discrete_inputs[addr], src, count * sizeof(uint8_t));
    pthread_rwlock_unlock(&g_data_model.discrete_lock);

    LOG_D("Written %u discrete inputs from addr 0x%04X", count, addr);
    return EG_OK;
}

/* 便捷函数：写入单个保持寄存器 */
int data_model_write_holding_register(uint16_t addr, uint16_t value)
{
    return data_model_write_holding_registers(addr, 1, &value);
}

/* 便捷函数：读取单个保持寄存器 */
int data_model_read_holding_register(uint16_t addr, uint16_t *value)
{
    return data_model_read_holding_registers(addr, 1, value);
}

/* 便捷函数：写入单个输入寄存器 */
int data_model_write_input_register(uint16_t addr, uint16_t value)
{
    return data_model_write_input_registers(addr, 1, &value);
}

/* 调试：打印寄存器范围的值 */
void data_model_dump_registers(uint16_t addr, uint16_t count)
{
    uint16_t i;
    uint16_t buffer[16];
    uint16_t read_count;

    if (!g_initialized) {
        LOG_E("Data model not initialized");
        return;
    }

    if (count == 0) {
        return;
    }

    LOG_D("Dump holding registers from 0x%04X, count=%u:", addr, count);

    while (count > 0) {
        read_count = (count > 16) ? 16 : count;

        if (data_model_read_holding_registers(addr, read_count, buffer) != EG_OK) {
            LOG_E("Failed to read registers at 0x%04X", addr);
            break;
        }

        for (i = 0; i < read_count; i++) {
            LOG_D("[0x%04X] = 0x%04X", addr + i, buffer[i]);
        }

        addr += read_count;
        count -= read_count;
    }
}

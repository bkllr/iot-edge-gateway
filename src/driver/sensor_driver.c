#include "sensor_driver.h"
#include "logger.h"
#include "data_model.h"
#include <math.h>

/* 静态驱动数组 */
static sensor_driver_t *g_drivers[MAX_SENSOR_DRIVERS];
static int g_driver_count = 0;

/* 数据采集线程相关 */
static pthread_t g_collector_thread;
static int g_poll_interval_ms = 1000;
static volatile int g_collector_running = 0;

/* 注册驱动 */
int sensor_register_driver(const sensor_driver_t *driver)
{
    if (driver == NULL) {
        LOG_E("Cannot register NULL driver");
        return EG_ERR_INVALID_PARAM;
    }

    if (g_driver_count >= MAX_SENSOR_DRIVERS) {
        LOG_E("Driver registry full, max %d drivers", MAX_SENSOR_DRIVERS);
        return EG_ERR_BUSY;
    }

    g_drivers[g_driver_count++] = (sensor_driver_t *)driver;
    LOG_I("Registered sensor driver: %s", driver->name);
    return EG_OK;
}

/* 初始化所有已注册驱动 */
int sensor_init_all(void)
{
    int ret;
    int success_count = 0;

    for (int i = 0; i < g_driver_count; i++) {
        if (g_drivers[i]->init != NULL) {
            ret = g_drivers[i]->init(NULL);
            if (ret == EG_OK) {
                LOG_I("Initialized driver: %s", g_drivers[i]->name);
                success_count++;
            } else {
                LOG_E("Failed to initialize driver: %s (ret=%d)", g_drivers[i]->name, ret);
            }
        }
    }

    LOG_I("Sensor init complete: %d/%d drivers initialized", success_count, g_driver_count);
    return (success_count > 0) ? EG_OK : EG_ERR_GENERAL;
}

/* 从所有驱动读取数据并汇总
 * 温湿度取I2C驱动，压力取SPI驱动
 */
int sensor_read_all(sensor_data_t *data)
{
    if (data == NULL) {
        return EG_ERR_INVALID_PARAM;
    }

    memset(data, 0, sizeof(sensor_data_t));
    int has_temp = 0, has_humidity = 0, has_pressure = 0;

    for (int i = 0; i < g_driver_count; i++) {
        if (g_drivers[i]->read_data != NULL) {
            sensor_data_t drv_data;
            int ret = g_drivers[i]->read_data(&drv_data);
            if (ret == EG_OK) {
                /* I2C驱动提供温湿度 */
                if (strstr(g_drivers[i]->name, "i2c") != NULL) {
                    data->temperature = drv_data.temperature;
                    data->humidity = drv_data.humidity;
                    has_temp = 1;
                    has_humidity = 1;
                }
                /* DHT11驱动提供温湿度 */
                if (strstr(g_drivers[i]->name, "dht11") != NULL) {
                    data->temperature = drv_data.temperature;
                    data->humidity = drv_data.humidity;
                    has_temp = 1;
                    has_humidity = 1;
                }
                /* SPI驱动提供压力 */
                if (strstr(g_drivers[i]->name, "spi") != NULL) {
                    data->pressure = drv_data.pressure;
                    has_pressure = 1;
                }
                data->timestamp = drv_data.timestamp;
            }
        }
    }

    if (!has_temp && !has_humidity && !has_pressure) {
        return EG_ERR_IO;
    }

    return EG_OK;
}

/* 关闭所有驱动 */
void sensor_close_all(void)
{
    for (int i = 0; i < g_driver_count; i++) {
        if (g_drivers[i]->close != NULL) {
            g_drivers[i]->close();
            LOG_I("Closed driver: %s", g_drivers[i]->name);
        }
    }
    g_driver_count = 0;
}

/* 数据采集线程函数 */
static void *collector_thread_func(void *arg)
{
    EG_UNUSED(arg);

    LOG_I("Sensor collector thread started, interval=%d ms", g_poll_interval_ms);

    while (g_collector_running && g_running) {
        sensor_data_t data;
        int ret = sensor_read_all(&data);
        
        if (ret == EG_OK) {
            /* 将浮点数据转换为uint16_t（乘以10保留1位小数） */
            uint16_t temp_reg = (uint16_t)(data.temperature * 10.0f + 0.5f);
            uint16_t humidity_reg = (uint16_t)(data.humidity * 10.0f + 0.5f);
            uint16_t pressure_reg = (uint16_t)(data.pressure * 10.0f + 0.5f);

            /* 写入输入寄存器 */
            data_model_write_input_register(REG_ADDR_TEMP_HUMIDITY_BASE + 0, temp_reg);
            data_model_write_input_register(REG_ADDR_TEMP_HUMIDITY_BASE + 1, humidity_reg);
            data_model_write_input_register(REG_ADDR_PRESSURE_BASE + 0, pressure_reg);

            LOG_D("Sensor data: temp=%.1f°C, humidity=%.1f%%, pressure=%.1f kPa",
                  data.temperature, data.humidity, data.pressure);
        } else {
            LOG_W("Failed to read sensor data");
        }

        /* 睡眠指定间隔 */
        usleep(g_poll_interval_ms * 1000);
    }

    LOG_I("Sensor collector thread stopped");
    return NULL;
}

/* 启动数据采集线程 */
int sensor_collector_start(int poll_interval_ms)
{
    if (poll_interval_ms <= 0) {
        LOG_E("Invalid poll interval: %d ms", poll_interval_ms);
        return EG_ERR_INVALID_PARAM;
    }

    if (g_collector_running) {
        LOG_W("Collector already running");
        return EG_ERR_BUSY;
    }

    g_poll_interval_ms = poll_interval_ms;
    g_collector_running = 1;

    int ret = pthread_create(&g_collector_thread, NULL, collector_thread_func, NULL);
    if (ret != 0) {
        LOG_E("Failed to create collector thread: %s", strerror(ret));
        g_collector_running = 0;
        return EG_ERR_GENERAL;
    }

    return EG_OK;
}

/* 停止数据采集线程 */
void sensor_collector_stop(void)
{
    if (!g_collector_running) {
        return;
    }

    g_collector_running = 0;
    pthread_join(g_collector_thread, NULL);
    LOG_I("Collector thread joined");
}

#include "dht11_driver.h"
#include "config_manager.h"
#include "logger.h"
#include <fcntl.h>
#include <unistd.h>

/* 函数前向声明 */
static int dht11_init(void *config);
static int dht11_read_data(sensor_data_t *data);
static void dht11_close(void);

/* 静态驱动实例 */
static sensor_driver_t dht11_driver = {
    "dht11",
    dht11_init,
    dht11_read_data,
    dht11_close
};

/* 静态文件描述符 */
static int g_dht11_fd = -1;

/* 获取当前时间毫秒数 */
static uint64_t get_time_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* DHT11初始化 */
static int dht11_init(void *config)
{
    EG_UNUSED(config);

    const char *device_path = config_get_string("sensor", "dht11_device", "/dev/dht11");
    
    LOG_I("Initializing DHT11 sensor driver, device: %s", device_path);

    g_dht11_fd = open(device_path, O_RDONLY);
    if (g_dht11_fd < 0) {
        LOG_E("Failed to open DHT11 device: %s", device_path);
        return EG_ERR_IO;
    }

    LOG_I("DHT11 sensor driver initialized successfully");
    return EG_OK;
}

/* DHT11读取数据 */
static int dht11_read_data(sensor_data_t *data)
{
    if (data == NULL) {
        return EG_ERR_INVALID_PARAM;
    }

    if (g_dht11_fd < 0) {
        LOG_E("DHT11 device not opened");
        return EG_ERR_IO;
    }

    unsigned char buf[16];
    ssize_t n;

    /* 尝试读取数据 */
    n = read(g_dht11_fd, buf, sizeof(buf) - 1);
    
    /* 如果读取失败，尝试lseek后重试 */
    if (n < 0) {
        lseek(g_dht11_fd, 0, SEEK_SET);
        n = read(g_dht11_fd, buf, sizeof(buf) - 1);
        if (n < 0) {
            LOG_E("Failed to read from DHT11 device");
            return EG_ERR_IO;
        }
    }
    
    buf[n] = '\0';

    /* 判断数据格式并解析 */
    if (n >= 4) {
        /* 野火 DHT11 驱动格式: 6字节 [湿度整数][湿度小数][温度整数][温度小数][?][?] */
        data->humidity = (float)buf[0] + (float)buf[1] / 10.0f;
        data->temperature = (float)buf[2] + (float)buf[3] / 10.0f;
    } else if (n == 5) {
        /* 格式1: 5字节二进制 [湿度整数][湿度小数][温度整数][温度小数][校验和] */
        unsigned char checksum = buf[0] + buf[1] + buf[2] + buf[3];
        if (checksum != buf[4]) {
            LOG_W("DHT11 checksum error");
            return EG_ERR_IO;
        }
        data->humidity = (float)buf[0] + (float)buf[1] / 100.0f;
        data->temperature = (float)buf[2] + (float)buf[3] / 100.0f;
    } else {
        /* 格式2: 文本格式如 "25.3 60.5\n" (温度 湿度) */
        float temp, humidity;
        if (sscanf((char *)buf, "%f %f", &temp, &humidity) == 2) {
            data->temperature = temp;
            data->humidity = humidity;
        } else {
            LOG_W("Failed to parse DHT11 data: %s", buf);
            return EG_ERR_IO;
        }
    }

    /* DHT11不提供压力 */
    data->pressure = 0.0f;

    /* 设置时间戳 */
    data->timestamp = get_time_ms();

    LOG_D("DHT11 read: temp=%.2f°C, humidity=%.2f%%",
          data->temperature, data->humidity);

    return EG_OK;
}

/* DHT11关闭 */
static void dht11_close(void)
{
    LOG_I("Closing DHT11 sensor driver");

    if (g_dht11_fd >= 0) {
        close(g_dht11_fd);
        g_dht11_fd = -1;
    }
}

/* 获取DHT11驱动实例 */
const sensor_driver_t *dht11_get_driver(void)
{
    return &dht11_driver;
}

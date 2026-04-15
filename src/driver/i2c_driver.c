#include "i2c_driver.h"
#include "logger.h"
#include <math.h>

/* I2C设备配置 */
#define I2C_DEVICE "/dev/i2c-1"
#define BME280_ADDR 0x76

/* 模拟数据基准值 */
#define TEMP_BASE     25.0f
#define TEMP_RANGE    3.0f
#define HUMIDITY_BASE 55.0f
#define HUMIDITY_RANGE 15.0f

/* 函数前向声明 */
static int i2c_init(void *config);
static int i2c_read_data(sensor_data_t *data);
static void i2c_close(void);

/* 静态驱动实例 */
static sensor_driver_t i2c_driver = {
    "i2c_bme280",
    i2c_init,
    i2c_read_data,
    i2c_close
};

/* 获取当前时间毫秒数 */
static uint64_t get_time_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* I2C初始化 */
static int i2c_init(void *config)
{
    EG_UNUSED(config);

    LOG_I("Initializing I2C sensor driver (BME280 style)");
    
    /* 设置随机种子 */
    srand((unsigned int)time(NULL));

#ifdef REAL_HARDWARE
    /* 真实硬件I2C初始化 */
    int fd = open(I2C_DEVICE, O_RDWR);
    if (fd < 0) {
        LOG_E("Failed to open I2C device: %s", I2C_DEVICE);
        return EG_ERR_IO;
    }
    
    /* 设置I2C从设备地址 */
    if (ioctl(fd, I2C_SLAVE, BME280_ADDR) < 0) {
        LOG_E("Failed to set I2C slave address: 0x%02X", BME280_ADDR);
        close(fd);
        return EG_ERR_IO;
    }
    
    /* 配置BME280传感器（软复位、配置寄存器等） */
    /* TODO: 实现真实的BME280初始化序列 */
    
    close(fd);
#endif

    LOG_I("I2C sensor driver initialized successfully");
    return EG_OK;
}

/* I2C读取数据 - 模拟BME280温湿度 */
static int i2c_read_data(sensor_data_t *data)
{
    if (data == NULL) {
        return EG_ERR_INVALID_PARAM;
    }

#ifdef REAL_HARDWARE
    /* 真实硬件I2C读取 */
    /* 
     * 实际实现应：
     * 1. 打开I2C设备
     * 2. 设置从设备地址
     * 3. 写入控制寄存器地址（如0xF7开始读取温度和压力）
     * 4. 读取原始数据（温度/压力/湿度各3字节）
     * 5. 根据BME280校准参数转换为实际值
     * 6. 关闭设备
     */
#endif

    /* 模拟数据生成 */
    static float time_counter = 0.0f;
    time_counter += 0.1f;

    /* 温度：基准25°C + sin周期变化 + 小随机噪声 */
    float temp_noise = ((float)(rand() % 100) - 50.0f) / 50.0f; /* ±1.0 */
    data->temperature = TEMP_BASE + TEMP_RANGE * sinf(time_counter) + temp_noise;

    /* 湿度：基准55% + 随机波动 */
    float humidity_noise = ((float)(rand() % 100) - 50.0f) / 50.0f * HUMIDITY_RANGE;
    data->humidity = HUMIDITY_BASE + humidity_noise;
    
    /* 限制湿度范围在0-100% */
    if (data->humidity < 0.0f) data->humidity = 0.0f;
    if (data->humidity > 100.0f) data->humidity = 100.0f;

    /* 压力置0（I2C驱动不提供压力） */
    data->pressure = 0.0f;

    /* 设置时间戳 */
    data->timestamp = get_time_ms();

    LOG_D("I2C read: temp=%.2f°C, humidity=%.2f%%", 
          data->temperature, data->humidity);

    return EG_OK;
}

/* I2C关闭 */
static void i2c_close(void)
{
    LOG_I("Closing I2C sensor driver");

#ifdef REAL_HARDWARE
    /* 真实硬件清理 */
    /* 如需要：发送睡眠命令给传感器 */
#endif
}

/* 获取I2C驱动实例 */
const sensor_driver_t *i2c_get_driver(void)
{
    return &i2c_driver;
}

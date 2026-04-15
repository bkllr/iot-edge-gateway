#include "spi_driver.h"
#include "logger.h"

/* SPI设备配置 */
#define SPI_DEVICE "/dev/spidev0.0"
#define SPI_SPEED   1000000  /* 1MHz */

/* 模拟数据基准值 */
#define PRESSURE_BASE  101.3f
#define PRESSURE_RANGE 5.0f

/* 函数前向声明 */
static int spi_init(void *config);
static int spi_read_data(sensor_data_t *data);
static void spi_close(void);

/* 静态驱动实例 */
static sensor_driver_t spi_driver = {
    "spi_pressure",
    spi_init,
    spi_read_data,
    spi_close
};

/* 获取当前时间毫秒数 */
static uint64_t get_time_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* SPI初始化 */
static int spi_init(void *config)
{
    EG_UNUSED(config);

    LOG_I("Initializing SPI sensor driver (Pressure sensor)");

#ifdef REAL_HARDWARE
    /* 真实硬件SPI初始化 */
    int fd = open(SPI_DEVICE, O_RDWR);
    if (fd < 0) {
        LOG_E("Failed to open SPI device: %s", SPI_DEVICE);
        return EG_ERR_IO;
    }
    
    /* 配置SPI参数 */
    uint8_t mode = SPI_MODE_0;
    uint8_t bits = 8;
    uint32_t speed = SPI_SPEED;
    
    if (ioctl(fd, SPI_IOC_WR_MODE, &mode) < 0) {
        LOG_E("Failed to set SPI mode");
        close(fd);
        return EG_ERR_IO;
    }
    
    if (ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0) {
        LOG_E("Failed to set SPI bits per word");
        close(fd);
        return EG_ERR_IO;
    }
    
    if (ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed) < 0) {
        LOG_E("Failed to set SPI max speed");
        close(fd);
        return EG_ERR_IO;
    }
    
    close(fd);
#endif

    LOG_I("SPI sensor driver initialized successfully");
    return EG_OK;
}

/* SPI读取数据 - 模拟压力传感器 */
static int spi_read_data(sensor_data_t *data)
{
    if (data == NULL) {
        return EG_ERR_INVALID_PARAM;
    }

#ifdef REAL_HARDWARE
    /* 真实硬件SPI读取 */
    /*
     * 实际实现应：
     * 1. 打开SPI设备
     * 2. 配置SPI传输参数（模式、位宽、速度）
     * 3. 发送读取命令（如0x00读取压力数据）
     * 4. 接收压力原始数据（通常为16位或24位）
     * 5. 根据传感器手册转换为实际压力值（kPa）
     * 6. 关闭设备
     */
#endif

    /* 模拟压力数据生成 */
    /* 基准101.3 kPa（标准大气压）+ 随机波动 ±5 kPa */
    float pressure_noise = ((float)(rand() % 100) - 50.0f) / 50.0f * PRESSURE_RANGE;
    data->pressure = PRESSURE_BASE + pressure_noise;

    /* 温湿度置0（SPI驱动不提供温湿度） */
    data->temperature = 0.0f;
    data->humidity = 0.0f;

    /* 设置时间戳 */
    data->timestamp = get_time_ms();

    LOG_D("SPI read: pressure=%.2f kPa", data->pressure);

    return EG_OK;
}

/* SPI关闭 */
static void spi_close(void)
{
    LOG_I("Closing SPI sensor driver");

#ifdef REAL_HARDWARE
    /* 真实硬件清理 */
    /* 如需要：发送断电或睡眠命令给传感器 */
#endif
}

/* 获取SPI驱动实例 */
const sensor_driver_t *spi_get_driver(void)
{
    return &spi_driver;
}

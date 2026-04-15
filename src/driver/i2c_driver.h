#ifndef __EDGE_GATEWAY_I2C_DRIVER_H__
#define __EDGE_GATEWAY_I2C_DRIVER_H__

#include "sensor_driver.h"

/* 获取I2C模拟驱动实例 */
const sensor_driver_t *i2c_get_driver(void);

#endif

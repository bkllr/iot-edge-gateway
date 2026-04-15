#ifndef __EDGE_GATEWAY_DATA_MODEL_H__
#define __EDGE_GATEWAY_DATA_MODEL_H__

#include "common.h"

/* 数据模型（Modbus寄存器映射表） */
typedef struct {
    uint16_t holding_registers[REG_HOLDING_COUNT];   /* 保持寄存器 */
    uint16_t input_registers[REG_INPUT_COUNT];       /* 输入寄存器 */
    uint8_t  coils[REG_COIL_COUNT];                  /* 线圈 */
    uint8_t  discrete_inputs[REG_DISCRETE_COUNT];    /* 离散输入 */
    pthread_rwlock_t holding_lock;
    pthread_rwlock_t input_lock;
    pthread_rwlock_t coil_lock;
    pthread_rwlock_t discrete_lock;
} data_model_t;

/* 初始化数据模型 */
int data_model_init(void);

/* 销毁数据模型 */
void data_model_destroy(void);

/* 获取数据模型实例（单例） */
data_model_t *data_model_get_instance(void);

/* 保持寄存器操作 */
int data_model_read_holding_registers(uint16_t addr, uint16_t count, uint16_t *dest);
int data_model_write_holding_registers(uint16_t addr, uint16_t count, const uint16_t *src);

/* 输入寄存器操作 */
int data_model_read_input_registers(uint16_t addr, uint16_t count, uint16_t *dest);
int data_model_write_input_registers(uint16_t addr, uint16_t count, const uint16_t *src);

/* 线圈操作 */
int data_model_read_coils(uint16_t addr, uint16_t count, uint8_t *dest);
int data_model_write_coils(uint16_t addr, uint16_t count, const uint8_t *src);

/* 离散输入操作 */
int data_model_read_discrete_inputs(uint16_t addr, uint16_t count, uint8_t *dest);
int data_model_write_discrete_inputs(uint16_t addr, uint16_t count, const uint8_t *src);

/* 便捷函数：写入单个保持寄存器 */
int data_model_write_holding_register(uint16_t addr, uint16_t value);

/* 便捷函数：读取单个保持寄存器 */
int data_model_read_holding_register(uint16_t addr, uint16_t *value);

/* 便捷函数：写入单个输入寄存器 */
int data_model_write_input_register(uint16_t addr, uint16_t value);

/* 调试：打印寄存器范围的值 */
void data_model_dump_registers(uint16_t addr, uint16_t count);

#endif

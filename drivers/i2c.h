//
// Created by Pars on 24.11.2026.
//

#ifndef STM32_BAREMETAL_I2C_H
#define STM32_BAREMETAL_I2C_H

#include <stddef.h>
#include <stdint.h>

enum i2c_status {
    I2C_OK,
    I2C_NACK,
    I2C_TIMEOUT,
    I2C_BAD_ARG
};

void i2c_init(void);
enum i2c_status i2c_probe(uint8_t addr);
enum i2c_status i2c_read_regs(uint8_t addr, uint8_t reg, uint8_t *buf, size_t len);
enum i2c_status i2c_write_reg(uint8_t addr, uint8_t reg, uint8_t value);

#endif //STM32_BAREMETAL_I2C_H

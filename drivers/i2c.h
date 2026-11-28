//
// Created by Pars on 24.11.2026.
//

#ifndef STM32_BAREMETAL_I2C_H
#define STM32_BAREMETAL_I2C_H

#include <stdint.h>

enum i2c_status {
    I2C_OK,
    I2C_NACK,
    I2C_TIMEOUT
};

void i2c_init(void);
enum i2c_status i2c_probe(uint8_t addr);

#endif //STM32_BAREMETAL_I2C_H

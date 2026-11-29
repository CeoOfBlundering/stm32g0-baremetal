//
// Created by Pars on 24.11.2026.
//

#include "i2c.h"
#include <stdbool.h>
#include "stm32g0xx.h"

#define GPIO_MODE_AF    2U   // MODER = 10b: alternate function (RM0444 §7.5.1)
#define GPIO_AF6_I2C1   6U   // DS12232: PB8/PB9 AF6 = I2C1_SCL/SDA

#define I2C_TIMING_PRESC 0x3U   // RM0444 Table 173: 16MHz, 100 kHz
#define I2C_TIMING_SCLL 0x13U
#define I2C_TIMING_SCLH 0xFU
#define I2C_TIMING_SDADEL 0x2U
#define I2C_TIMING_SCLDEL 0x4U  // End of Table 173

#define I2C_TIMEOUT_LOOPS 100000U  // upper bound for every flag wait
#define I2C_MAX_NBYTES 255U // NBYTES is 8 bits; more needs RELOAD.

static bool wait_flag(uint32_t mask, bool set) {
    bool flag = (((I2C1->ISR & mask) != 0U) == set);
    uint32_t i = 0U;
    while (!flag && (i < I2C_TIMEOUT_LOOPS)) {
        i++;
        flag = (((I2C1->ISR & mask) != 0U) == set);
    }
    return flag;
}

enum i2c_status i2c_probe(uint8_t addr) {
    enum i2c_status status;
    if (wait_flag(I2C_ISR_BUSY, false)) {
        I2C1->CR2 = (((uint32_t)addr << 1U) << I2C_CR2_SADD_Pos)
                    | I2C_CR2_AUTOEND | I2C_CR2_START;
        if (wait_flag(I2C_ISR_STOPF, true)) {
            if ((I2C1->ISR & I2C_ISR_NACKF) != 0U) {
                status = I2C_NACK;
            }
            else {
                status = I2C_OK;
            }
        }
        else {
            status = I2C_TIMEOUT;
        }
    }
    else {
        status = I2C_TIMEOUT;
    }
    I2C1->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF;
    return status;
}

// Waits for `flag` or a NACK. On NACK the hardware sends STOP by itself
// (RM0444 §32.4.9), so STOPF is waited for before returning I2C_NACK.
static enum i2c_status wait_or_nack(uint32_t flag) {
    enum i2c_status status = I2C_TIMEOUT;
    if (wait_flag(flag | I2C_ISR_NACKF, true)) {
        if ((I2C1->ISR & I2C_ISR_NACKF) != 0U) {
            (void)wait_flag(I2C_ISR_STOPF, true);
            status = I2C_NACK;
        }
        else {
            status = I2C_OK;
        }
    }
    return status;
}

// Phase 1 of a register read: address + W, register number, no STOP.
// On I2C_OK, TC is set and SCL is held low, ready for a repeated start.
static enum i2c_status send_reg_addr(uint8_t addr, uint8_t reg) {
    enum i2c_status status = I2C_TIMEOUT;
    if (wait_flag(I2C_ISR_BUSY, false)) {
        I2C1->CR2 = (((uint32_t)addr << 1U) << I2C_CR2_SADD_Pos)
                    | (1U << I2C_CR2_NBYTES_Pos) | I2C_CR2_START;
        status = wait_or_nack(I2C_ISR_TXIS);
        if (status == I2C_OK) {
            I2C1->TXDR = reg;
            status = wait_or_nack(I2C_ISR_TC);
        }
    }
    return status;
}

static enum i2c_status read_bytes(uint8_t addr, uint8_t *buf, size_t len) {
    enum i2c_status status = I2C_OK;
    I2C1->CR2 = (((uint32_t)addr << 1U) << I2C_CR2_SADD_Pos)
                | I2C_CR2_RD_WRN | ((uint32_t)len << I2C_CR2_NBYTES_Pos)
                | I2C_CR2_AUTOEND | I2C_CR2_START;
    for (size_t i = 0U; (i < len) && (status == I2C_OK); i++) {
        status = wait_or_nack(I2C_ISR_RXNE);
        if (status == I2C_OK) {
            buf[i] = (uint8_t)I2C1->RXDR;
        }
    }
    if (status == I2C_OK) {
        status = wait_flag(I2C_ISR_STOPF, true) ? I2C_OK : I2C_TIMEOUT;
    }
    return status;
}

enum i2c_status i2c_read_regs(uint8_t addr, uint8_t reg, uint8_t *buf, size_t len) {
    enum i2c_status status;
    if ((len > 0U) && (len <= I2C_MAX_NBYTES) && (buf != NULL)) {
        status = send_reg_addr(addr, reg);
        if (status == I2C_OK) {
            status = read_bytes(addr, buf, len);
        }
        I2C1->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF;
    }
    else {
        status = I2C_BAD_ARG;
    }
    return status;
}

void i2c_init(void) {
    RCC->IOPENR |= RCC_IOPENR_GPIOBEN;
    (void)RCC->IOPENR; // read back: clock active 2 cycles after enable (RM0444 §5.2.17).
    RCC->APBENR1 |= RCC_APBENR1_I2C1EN;

    GPIOB->OTYPER |= GPIO_OTYPER_OT8 | GPIO_OTYPER_OT9;

    GPIOB->AFR[1] &= ~((GPIO_AFRH_AFSEL8_Msk) | (GPIO_AFRH_AFSEL9_Msk));
    GPIOB->AFR[1] |= (GPIO_AF6_I2C1 << GPIO_AFRH_AFSEL8_Pos) | (GPIO_AF6_I2C1 << GPIO_AFRH_AFSEL9_Pos);

    GPIOB->MODER &= ~((GPIO_MODER_MODE8_Msk) | (GPIO_MODER_MODE9_Msk));
    GPIOB->MODER |= (GPIO_MODE_AF << GPIO_MODER_MODE8_Pos) | (GPIO_MODE_AF << GPIO_MODER_MODE9_Pos);

    I2C1->TIMINGR = (I2C_TIMING_PRESC << I2C_TIMINGR_PRESC_Pos)
                  | (I2C_TIMING_SCLL << I2C_TIMINGR_SCLL_Pos)
                  | (I2C_TIMING_SCLH << I2C_TIMINGR_SCLH_Pos)
                  | (I2C_TIMING_SDADEL << I2C_TIMINGR_SDADEL_Pos)
                  | (I2C_TIMING_SCLDEL << I2C_TIMINGR_SCLDEL_Pos);
    I2C1->CR1 |= I2C_CR1_PE;
}

// Single write transfer: S, addr+W, reg, value, P. No direction change, so no
// repeated start. On a NACK of any byte the hardware sends STOP by itself.
enum i2c_status i2c_write_reg(uint8_t addr, uint8_t reg, uint8_t value) {
    enum i2c_status status = I2C_TIMEOUT;
    if (wait_flag(I2C_ISR_BUSY, false)) {
        I2C1->CR2 = (((uint32_t)addr << 1U) << I2C_CR2_SADD_Pos)
                    | (2U << I2C_CR2_NBYTES_Pos) | I2C_CR2_AUTOEND | I2C_CR2_START;
        status = wait_or_nack(I2C_ISR_TXIS);
        if (status == I2C_OK) {
            I2C1->TXDR = reg;
            status = wait_or_nack(I2C_ISR_TXIS);
        }
        if (status == I2C_OK) {
            I2C1->TXDR = value;
            status = wait_or_nack(I2C_ISR_STOPF);
        }
    }
    I2C1->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF;
    return status;
}

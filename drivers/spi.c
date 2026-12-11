//
// Created by Pars on 8.12.2026.
//

#include "spi.h"

#include <stdbool.h>

#include "gpio.h"
#include "stm32g0xx.h"

#define SPI_DS_8BIT       7U             // DS[3:0] = 0111b: 8-bit frame (RM0444 §35.9.2)
#define GPIO_AF1_SPI2     1U             // DS12232 Table 15: PC2/PC3 AF1 = SPI2_MISO/MOSI
#define SPI_TIMEOUT_LOOPS 10000U         // ~5-8 ms at 16 MHz, >100x a 32 us byte at 250 kHz
#define SPI_DUMMY_BYTE    ((uint8_t)0xFFU) // idle-high MOSI byte for receive-only transfers (SD/SPI)

static bool wait_flag(uint32_t mask, bool set) {
    bool flag = (((SPI2->SR & mask) != 0U) == set);
    uint32_t i = 0U;
    while (!flag && (i < SPI_TIMEOUT_LOOPS)) {
        i++;
        flag = (((SPI2->SR & mask) != 0U) == set);
    }
    return flag;
}

void spi_init(void) {
    RCC->IOPENR |= RCC_IOPENR_GPIOAEN | RCC_IOPENR_GPIOCEN;
    RCC->APBENR1 |= RCC_APBENR1_SPI2EN;

    // Dummy reads ensure peripheral clocks are active before register access (RM0444 §5.2.17).
    volatile uint32_t dummy = RCC->IOPENR;
    dummy = RCC->APBENR1;
    (void)dummy;

    // Pre-set CS pins HIGH before enabling output mode to avoid a low glitch at boot.
    GPIOC->BSRR = GPIO_BSRR_BS0 | GPIO_BSRR_BS1;

    // PA0 = SPI2_SCK (AF0, DS12232 Table 13); configure AFR/OSPEEDR before MODER.
    GPIOA->AFR[0] &= ~GPIO_AFRL_AFSEL0_Msk;
    GPIOA->OSPEEDR &= ~GPIO_OSPEEDR_OSPEED0_Msk;
    GPIOA->OSPEEDR |= (GPIO_SPEED_HIGH << GPIO_OSPEEDR_OSPEED0_Pos);
    GPIOA->MODER &= ~GPIO_MODER_MODE0_Msk;
    GPIOA->MODER |= (GPIO_MODE_AF << GPIO_MODER_MODE0_Pos);

    // PC0/PC1 = software CS, PC2/PC3 = SPI2_MISO/MOSI (AF1, DS12232 Table 15).
    GPIOC->AFR[0] &= ~(GPIO_AFRL_AFSEL2_Msk | GPIO_AFRL_AFSEL3_Msk);
    GPIOC->AFR[0] |= ((GPIO_AF1_SPI2 << GPIO_AFRL_AFSEL2_Pos)
                    | (GPIO_AF1_SPI2 << GPIO_AFRL_AFSEL3_Pos));
    GPIOC->OSPEEDR &= ~(GPIO_OSPEEDR_OSPEED0_Msk | GPIO_OSPEEDR_OSPEED1_Msk
                      | GPIO_OSPEEDR_OSPEED2_Msk | GPIO_OSPEEDR_OSPEED3_Msk);
    GPIOC->OSPEEDR |= ((GPIO_SPEED_HIGH << GPIO_OSPEEDR_OSPEED0_Pos)
                     | (GPIO_SPEED_HIGH << GPIO_OSPEEDR_OSPEED1_Pos)
                     | (GPIO_SPEED_HIGH << GPIO_OSPEEDR_OSPEED2_Pos)
                     | (GPIO_SPEED_HIGH << GPIO_OSPEEDR_OSPEED3_Pos));
    GPIOC->MODER &= ~(GPIO_MODER_MODE0_Msk | GPIO_MODER_MODE1_Msk
                    | GPIO_MODER_MODE2_Msk | GPIO_MODER_MODE3_Msk);
    GPIOC->MODER |= ((GPIO_MODE_OUTPUT << GPIO_MODER_MODE0_Pos)
                   | (GPIO_MODE_OUTPUT << GPIO_MODER_MODE1_Pos)
                   | (GPIO_MODE_AF << GPIO_MODER_MODE2_Pos)
                   | (GPIO_MODE_AF << GPIO_MODER_MODE3_Pos));

    // Mode 0 (CPOL=0, CPHA=0), MSB-first; SSM|SSI prevents MODF with software CS (RM0444 §35.5.5).
    SPI2->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI
              | ((uint32_t)SPI_SPEED_250KHZ << SPI_CR1_BR_Pos);

    // 8-bit frame; FRXTH = 1 raises RXNE at 8 bits instead of 16 (RM0444 §35.5.9, §35.9.2).
    SPI2->CR2 = (SPI_DS_8BIT << SPI_CR2_DS_Pos) | SPI_CR2_FRXTH;

    SPI2->CR1 |= SPI_CR1_SPE;
}

enum spi_status spi_set_speed(enum spi_speed speed) {
    enum spi_status status = SPI_OK;
    switch (speed) {
        case SPI_SPEED_250KHZ:
        case SPI_SPEED_2MHZ:
        case SPI_SPEED_4MHZ:
            // Wait for TXE=1 and BSY=0 before clearing SPE (RM0444 §35.5.8, ES0418 §2.14.1).
            if (wait_flag(SPI_SR_TXE, true) && wait_flag(SPI_SR_BSY, false)) {
                SPI2->CR1 &= ~(SPI_CR1_SPE | SPI_CR1_BR_Msk);
                SPI2->CR1 |= ((uint32_t)speed << SPI_CR1_BR_Pos);
                SPI2->CR1 |= SPI_CR1_SPE;
            }
            else {
                status = SPI_TIMEOUT;
            }
            break;
        default:
            status = SPI_BAD_ARG;
            break;
    }
    return status;
}

void spi_cs_low(enum spi_device dev) {
    switch (dev) {
        case SPI_DEV_SD:
            GPIOC->BSRR = GPIO_BSRR_BR0;
            break;
        case SPI_DEV_CAN:
            GPIOC->BSRR = GPIO_BSRR_BR1;
            break;
        default:
            break;
    }
}

void spi_cs_high(enum spi_device dev) {
    // Ensure final SCK edge finishes before releasing software CS (RM0444 §35.5.9).
    (void)wait_flag(SPI_SR_BSY, false);
    switch (dev) {
        case SPI_DEV_SD:
            GPIOC->BSRR = GPIO_BSRR_BS0;
            break;
        case SPI_DEV_CAN:
            GPIOC->BSRR = GPIO_BSRR_BS1;
            break;
        default:
            break;
    }
}

enum spi_status spi_transfer_byte(uint8_t tx, uint8_t *rx) {
    enum spi_status status = wait_flag(SPI_SR_TXE, true) ? SPI_OK : SPI_TIMEOUT;
    // Force 8-bit bus accesses (STRB/LDRB) so SPI2 does not pack 2 bytes per access (RM0444 §35.5.9).
    if (status == SPI_OK) {
        *(volatile uint8_t *)&SPI2->DR = tx;
        status = wait_flag(SPI_SR_RXNE, true) ? SPI_OK : SPI_TIMEOUT;
        if (status == SPI_OK) {
            uint8_t data = *(volatile uint8_t *)&SPI2->DR;
            if (rx != NULL) {
                *rx = data;
            }
        }
    }
    return status;
}

enum spi_status spi_transfer(const uint8_t *tx, uint8_t *rx, size_t len) {
    enum spi_status status = SPI_OK;
    for (size_t i = 0U; (i < len) && (status == SPI_OK); i++) {
        uint8_t out = (tx != NULL) ? tx[i] : SPI_DUMMY_BYTE;
        uint8_t *in = (rx != NULL) ? &rx[i] : NULL;
        status = spi_transfer_byte(out, in);
    }
    return status;
}


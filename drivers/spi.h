//
// Created by Pars on 8.12.2026.
//

#ifndef STM32_BAREMETAL_SPI_H
#define STM32_BAREMETAL_SPI_H
#include <stddef.h>
#include <stdint.h>

enum spi_status {
    SPI_OK,
    SPI_TIMEOUT,
    SPI_BAD_ARG
};

enum spi_device {
    SPI_DEV_SD, // PC0
    SPI_DEV_CAN // PC1
};

enum spi_speed {
    SPI_SPEED_250KHZ = 5, // BR[2:0] = 101 (fPCLK / 64)
    SPI_SPEED_2MHZ   = 2, // BR[2:0] = 010 (fPCLK / 8)
    SPI_SPEED_4MHZ   = 1  // BR[2:0] = 001 (fPCLK / 4)
};

// Initializes SPI2 (Mode 0, 8-bit, 250 kHz, MSB-first) with both CS pins idle HIGH.
void spi_init(void);

enum spi_status spi_set_speed(enum spi_speed speed);

// Software chip-select control; spi_cs_high() waits for BSY = 0 before releasing CS.
void spi_cs_low(enum spi_device dev);
void spi_cs_high(enum spi_device dev);

enum spi_status spi_transfer_byte(uint8_t tx, uint8_t *rx);
enum spi_status spi_transfer(const uint8_t *tx, uint8_t *rx, size_t len);

#endif //STM32_BAREMETAL_SPI_H


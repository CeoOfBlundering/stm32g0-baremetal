//
// MCP2515 CAN controller over SPI2 (CS = PC1). Datasheet: Microchip DS20001801.
//

#ifndef STM32_BAREMETAL_MCP2515_H
#define STM32_BAREMETAL_MCP2515_H

#include <stdint.h>

// Public register addresses needed for diagnostics / mode inspection (DS20001801 §10.4).
#define MCP2515_REG_CANSTAT 0x0EU
#define MCP2515_REG_CANCTRL 0x0FU

#define MCP2515_STD_ID_MAX  0x7FFU  // 11-bit standard CAN 2.0A identifier
#define MCP2515_MAX_DLC     8U      // maximum CAN 2.0A data payload bytes

enum mcp2515_status {
    MCP2515_OK,
    MCP2515_NO_DATA,
    MCP2515_BUS_ERROR,
    MCP2515_TIMEOUT,
    MCP2515_BAD_ARG
};

enum mcp2515_mode {
    MCP2515_MODE_NORMAL = 0x00,
    MCP2515_MODE_LOOPBACK = 0x40,
    MCP2515_MODE_CONFIGURATION = 0x80
};

struct mcp2515_frame {
    uint16_t id;
    uint8_t dlc;
    uint8_t data[MCP2515_MAX_DLC];
};

// Sends SPI RESET (0xC0) and polls CANSTAT until the chip enters Configuration mode.
enum mcp2515_status mcp2515_reset(void);

enum mcp2515_status mcp2515_read_reg(uint8_t addr, uint8_t *out);
enum mcp2515_status mcp2515_write_reg(uint8_t addr, uint8_t value);
enum mcp2515_status mcp2515_bit_modify(uint8_t addr, uint8_t mask, uint8_t data);

enum mcp2515_status mcp2515_set_mode(enum mcp2515_mode mode);
enum mcp2515_status mcp2515_init(enum mcp2515_mode mode);

// Standard 11-bit data frames via TXB0 / RXB0. mcp2515_recv() is non-blocking (MCP2515_NO_DATA).
enum mcp2515_status mcp2515_send(const struct mcp2515_frame *frame);
enum mcp2515_status mcp2515_recv(struct mcp2515_frame *out);

#endif // STM32_BAREMETAL_MCP2515_H


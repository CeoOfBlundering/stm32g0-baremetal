//
// MCP2515 CAN controller over SPI2 (CS = PC1). Datasheet: Microchip DS20001801.
//

#include "mcp2515.h"

#include <stdbool.h>
#include <stddef.h>

#include "spi.h"

// SPI instruction opcodes (DS20001801 Table 12-1).
#define CMD_RESET       0xC0U
#define CMD_READ        0x03U
#define CMD_WRITE       0x02U
#define CMD_BIT_MODIFY  0x05U
#define CMD_RTS_TXB0    0x81U

#define DUMMY_BYTE      0xFFU

#define REG_CNF3        0x28U
#define REG_CNF2        0x29U
#define REG_CNF1        0x2AU
#define REG_CANINTF     0x2CU
#define REG_TXB0CTRL    0x30U
#define REG_TXB0SIDH    0x31U
#define REG_TXB0SIDL    0x32U
#define REG_TXB0DLC     0x35U
#define REG_TXB0D0      0x36U
#define REG_RXB0CTRL    0x60U
#define REG_RXB0SIDH    0x61U
#define REG_RXB0SIDL    0x62U
#define REG_RXB0DLC     0x65U
#define REG_RXB0D0      0x66U

#define CANINTF_RX0IF   0x01U  // bit 0: RXB0 full (DS20001801 §7.2)
#define TXB_TXREQ       0x08U  // bit 3: TX buffer pending transmission (DS20001801 §3.2)
#define DLC_Msk         0x0FU  // DLC[3:0]
#define SID_HIGH_SHIFT  3U     // SID[10:3] stored in SIDH[7:0]
#define SID_LOW_Msk     0x07U  // SID[2:0] stored in SIDL[7:5] (EXIDE=0)
#define SID_LOW_Pos     5U

// 100 polls: ~10 ms at 250 kHz SPI, well above a ~250 us 8-byte CAN frame at 500 kbps.
#define TX_POLLS        100U

// 500 kbps @ 8 MHz: 8 TQ/bit (Sync=1, Prop=2, PS1=3, PS2=2, 75% sample point, DS20001801 §5.7)
#define CNF1_500KBPS_8MHZ    0x00U
#define CNF2_500KBPS_8MHZ    0x91U
#define CNF3_500KBPS_8MHZ    0x01U
#define RXB0CTRL_ACCEPT_ALL  0x60U  // RXM[1:0] = 11b: receive any valid frame (DS20001801 §4.5)

// CANSTAT (0x0E) / CANCTRL (0x0F): OPMOD/REQOP[2:0] at bits [7:5] (DS20001801 §10.4).
#define OPMOD_Pos       5U
#define OPMOD_Msk       (0x07U << OPMOD_Pos)
#define MODE_CONFIG     (0x04U << OPMOD_Pos)  // 100b -> 0x80

// 100 polls: ~10 ms at 250 kHz SPI or ~0.6 ms at 4 MHz, well above the 16 us OST (128/8 MHz).
#define RESET_POLLS     100U

static enum mcp2515_status from_spi(enum spi_status st) {
    return (st == SPI_OK) ? MCP2515_OK : MCP2515_BUS_ERROR;
}

enum mcp2515_status mcp2515_read_reg(uint8_t addr, uint8_t *out) {
    enum mcp2515_status status = MCP2515_BAD_ARG;
    if (out != NULL) {
        const uint8_t tx[3] = {CMD_READ, addr, DUMMY_BYTE};
        uint8_t rx[3] = {0U};
        spi_cs_low(SPI_DEV_CAN);
        status = from_spi(spi_transfer(tx, rx, sizeof(tx)));
        spi_cs_high(SPI_DEV_CAN);
        if (status == MCP2515_OK) {
            *out = rx[2];
        }
    }
    return status;
}

enum mcp2515_status mcp2515_write_reg(uint8_t addr, uint8_t value) {
    const uint8_t tx[3] = {CMD_WRITE, addr, value};
    spi_cs_low(SPI_DEV_CAN);
    enum mcp2515_status status = from_spi(spi_transfer(tx, NULL, sizeof(tx)));
    spi_cs_high(SPI_DEV_CAN);
    return status;
}

enum mcp2515_status mcp2515_bit_modify(uint8_t addr, uint8_t mask, uint8_t data) {
    const uint8_t tx[4] = {CMD_BIT_MODIFY, addr, mask, data};
    spi_cs_low(SPI_DEV_CAN);
    enum mcp2515_status status = from_spi(spi_transfer(tx, NULL, sizeof(tx)));
    spi_cs_high(SPI_DEV_CAN);
    return status;
}

enum mcp2515_status mcp2515_reset(void) {
    const uint8_t cmd = CMD_RESET;
    spi_cs_low(SPI_DEV_CAN);
    enum mcp2515_status status = from_spi(spi_transfer(&cmd, NULL, 1U));
    spi_cs_high(SPI_DEV_CAN);

    if (status == MCP2515_OK) {
        bool ready = false;
        for (uint32_t i = 0U; (i < RESET_POLLS) && !ready && (status == MCP2515_OK); i++) {
            uint8_t canstat = 0U;
            status = mcp2515_read_reg(MCP2515_REG_CANSTAT, &canstat);
            if ((status == MCP2515_OK) && ((canstat & OPMOD_Msk) == MODE_CONFIG)) {
                ready = true;
            }
        }
        if ((status == MCP2515_OK) && !ready) {
            status = MCP2515_TIMEOUT;
        }
    }
    return status;
}

enum mcp2515_status mcp2515_set_mode(enum mcp2515_mode mode) {
    enum mcp2515_status status;
    switch (mode) {
        case MCP2515_MODE_NORMAL:
        case MCP2515_MODE_LOOPBACK:
        case MCP2515_MODE_CONFIGURATION:
            status = MCP2515_OK;
            break;
        default:
            status = MCP2515_BAD_ARG;
            break;
    }
    if (status == MCP2515_OK) {
        status = mcp2515_bit_modify(MCP2515_REG_CANCTRL, OPMOD_Msk, (uint8_t)mode);
        bool ready = false;
        for (uint32_t i = 0U; (i < RESET_POLLS) && !ready && (status == MCP2515_OK); i++) {
            uint8_t canstat = 0U;
            status = mcp2515_read_reg(MCP2515_REG_CANSTAT, &canstat);
            if ((status == MCP2515_OK) && ((canstat & OPMOD_Msk) == (uint8_t)mode)) {
                ready = true;
            }
        }
        if ((status == MCP2515_OK) && !ready) {
            status = MCP2515_TIMEOUT;
        }
    }
    return status;
}

enum mcp2515_status mcp2515_init(enum mcp2515_mode mode) {
    enum mcp2515_status status = mcp2515_reset();
    if (status == MCP2515_OK) {
        status = mcp2515_write_reg(REG_CNF1, CNF1_500KBPS_8MHZ);
    }
    if (status == MCP2515_OK) {
        status = mcp2515_write_reg(REG_CNF2, CNF2_500KBPS_8MHZ);
    }
    if (status == MCP2515_OK) {
        status = mcp2515_write_reg(REG_CNF3, CNF3_500KBPS_8MHZ);
    }
    if (status == MCP2515_OK) {
        status = mcp2515_write_reg(REG_RXB0CTRL, RXB0CTRL_ACCEPT_ALL);
    }
    if (status == MCP2515_OK) {
        status = mcp2515_set_mode(mode);
    }
    return status;
}

enum mcp2515_status mcp2515_send(const struct mcp2515_frame *frame) {
    enum mcp2515_status status = MCP2515_BAD_ARG;
    if ((frame != NULL) && (frame->id <= MCP2515_STD_ID_MAX) && (frame->dlc <= MCP2515_MAX_DLC)) {
        bool free_buf = false;
        status = MCP2515_OK;
        for (uint32_t i = 0U; (i < TX_POLLS) && !free_buf && (status == MCP2515_OK); i++) {
            uint8_t ctrl = 0U;
            status = mcp2515_read_reg(REG_TXB0CTRL, &ctrl);
            if ((status == MCP2515_OK) && ((ctrl & TXB_TXREQ) == 0U)) {
                free_buf = true;
            }
        }
        if ((status == MCP2515_OK) && !free_buf) {
            status = MCP2515_TIMEOUT;
        }
        if (status == MCP2515_OK) {
            uint8_t sidh = (uint8_t)(frame->id >> SID_HIGH_SHIFT);
            uint8_t sidl = (uint8_t)((frame->id & SID_LOW_Msk) << SID_LOW_Pos);
            status = mcp2515_write_reg(REG_TXB0SIDH, sidh);
            if (status == MCP2515_OK) {
                status = mcp2515_write_reg(REG_TXB0SIDL, sidl);
            }
            if (status == MCP2515_OK) {
                status = mcp2515_write_reg(REG_TXB0DLC, frame->dlc);
            }
            for (uint8_t i = 0U; (i < frame->dlc) && (status == MCP2515_OK); i++) {
                status = mcp2515_write_reg((uint8_t)(REG_TXB0D0 + i), frame->data[i]);
            }
            if (status == MCP2515_OK) {
                const uint8_t rts = CMD_RTS_TXB0;
                spi_cs_low(SPI_DEV_CAN);
                status = from_spi(spi_transfer(&rts, NULL, 1U));
                spi_cs_high(SPI_DEV_CAN);
            }
        }
    }
    return status;
}

enum mcp2515_status mcp2515_recv(struct mcp2515_frame *out) {
    enum mcp2515_status status = MCP2515_BAD_ARG;
    if (out != NULL) {
        uint8_t canintf = 0U;
        status = mcp2515_read_reg(REG_CANINTF, &canintf);
        if (status == MCP2515_OK) {
            if ((canintf & CANINTF_RX0IF) == 0U) {
                status = MCP2515_NO_DATA;
            }
            else {
                uint8_t sidh = 0U;
                uint8_t sidl = 0U;
                uint8_t dlc_reg = 0U;
                status = mcp2515_read_reg(REG_RXB0SIDH, &sidh);
                if (status == MCP2515_OK) {
                    status = mcp2515_read_reg(REG_RXB0SIDL, &sidl);
                }
                if (status == MCP2515_OK) {
                    status = mcp2515_read_reg(REG_RXB0DLC, &dlc_reg);
                }
                if (status == MCP2515_OK) {
                    uint8_t dlc = (uint8_t)(dlc_reg & DLC_Msk);
                    if (dlc > MCP2515_MAX_DLC) {
                        dlc = MCP2515_MAX_DLC;
                    }
                    out->id = (uint16_t)(((uint16_t)sidh << SID_HIGH_SHIFT)
                                       | ((uint16_t)sidl >> SID_LOW_Pos));
                    out->dlc = dlc;
                    for (uint8_t i = 0U; (i < dlc) && (status == MCP2515_OK); i++) {
                        status = mcp2515_read_reg((uint8_t)(REG_RXB0D0 + i), &out->data[i]);
                    }
                }
                if (status == MCP2515_OK) {
                    // Clear RX0IF so RXB0 is unlocked for the next incoming frame (DS20001801 §4.2).
                    status = mcp2515_bit_modify(REG_CANINTF, CANINTF_RX0IF, 0x00U);
                }
            }
        }
    }
    return status;
}

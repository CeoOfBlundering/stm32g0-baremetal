//
// Created by Pars on 22.11.2026.
//

#include "commands.h"

#include <string.h>

#include "i2c.h"
#include "uart.h"

#define FW_VERSION "stm32-baremetal 0.1.0"

#define I2C_ADDR_FIRST 0x08U  // 0x00-0x07 and 0x78-0x7F are reserved (I2C spec)
#define I2C_ADDR_LAST  0x77U

static void cmd_help(size_t argc, char *argv[]);
static void cmd_version(size_t argc, char *argv[]);
static void cmd_uart(size_t argc, char *argv[]);
static void cmd_i2c(size_t argc, char *argv[]);

const struct cli_command cli_commands[] = {
    { "help",    cmd_help,    "list commands" },
    { "version", cmd_version, "firmware version" },
    { "uart",    cmd_uart,    "uart stats: RX drop and overrun counters" },
    { "i2c",     cmd_i2c,     "i2c scan: list responding 7-bit addresses" },
};

const size_t cli_commands_count = sizeof(cli_commands) / sizeof(cli_commands[0]);

static void cmd_help(size_t argc, char *argv[]) {
    for (size_t i = 0U; i < cli_commands_count; i++) {
        cli_print(cli_commands[i].name);
        cli_print("  ");
        cli_print(cli_commands[i].help);
        cli_print("\r\n");
    }
    (void)argc;
    (void)argv;
}

static void cmd_version(size_t argc, char *argv[]) {
    cli_print(FW_VERSION "\r\n");
    (void)argc;
    (void)argv;
}

static void cmd_uart(size_t argc, char *argv[]) {
    if ((argc == 2U) && (strcmp(argv[1], "stats") == 0)) {
        cli_print("rx_dropped: ");
        cli_print_u32(uart_get_rx_dropped());
        cli_print("\r\nrx_overruns: ");
        cli_print_u32(uart_get_rx_overruns());
        cli_print("\r\n");
    }
    else {
        cli_print("usage: uart stats\r\n");
    }
}

static void i2c_scan(void) {
    uint32_t found = 0U;
    bool stuck = false;
    for (uint8_t addr = I2C_ADDR_FIRST; (addr <= I2C_ADDR_LAST) && !stuck; addr++) {
        enum i2c_status st = i2c_probe(addr);
        if (st == I2C_OK) {
            cli_print_hex8(addr);
            cli_print("\r\n");
            found++;
        }
        else if (st == I2C_TIMEOUT) {
            cli_print("timeout at ");
            cli_print_hex8(addr);
            cli_print(", bus stuck?\r\n");
            stuck = true;
        }
        else {
            // I2C_NACK: nobody at this address
        }
    }
    cli_print_u32(found);
    cli_print(" device(s) found\r\n");
}

static void cmd_i2c(size_t argc, char *argv[]) {
    if ((argc == 2U) && (strcmp(argv[1], "scan") == 0)) {
        i2c_scan();
    }
    else {
        cli_print("usage: i2c scan\r\n");
    }
}

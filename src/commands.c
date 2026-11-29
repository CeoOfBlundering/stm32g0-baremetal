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

#define MPU6050_ADDR       0x68U  // AD0 low (GY-521 default)
#define MPU6050_WHO_AM_I   0x75U  // reads 0x68 on a genuine MPU6050
#define MPU6050_PWR_MGMT_1 0x6BU  // reset value 0x40: SLEEP = 1
#define MPU6050_ACCEL_XOUT_H 0x3BU  // X, Y, Z: 6 bytes, high byte first
#define MPU6050_ACCEL_BYTES  6U

static void print_stat(const char *name, uint32_t value);
static void cmd_help(size_t argc, char *argv[]);
static void cmd_version(size_t argc, char *argv[]);
static void cmd_uart(size_t argc, char *argv[]);
static void cmd_i2c(size_t argc, char *argv[]);
static void cmd_imu(size_t argc, char *argv[]);
static void imu_accel_raw(void);

const struct cli_command cli_commands[] = {
    { "help",    cmd_help,    "list commands" },
    { "version", cmd_version, "firmware version" },
    { "uart",    cmd_uart,    "uart stats: RX drop and overrun counters" },
    { "i2c",     cmd_i2c,     "i2c scan: list responding 7-bit addresses" },
    { "imu",     cmd_imu,     "imu whoami | status | wake | accel" },
};

const size_t cli_commands_count = sizeof(cli_commands) / sizeof(cli_commands[0]);

// One "name: value" line; keeps the format of every stats command in one place.
static void print_stat(const char *name, uint32_t value) {
    cli_print(name);
    cli_print(": ");
    cli_print_u32(value);
    cli_print("\r\n");
}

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
        print_stat("rx_dropped", uart_get_rx_dropped());
        print_stat("rx_overruns", uart_get_rx_overruns());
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

static const char *i2c_status_str(enum i2c_status st) {
    const char *s;
    if (st == I2C_OK) {
        s = "ok";
    }
    else if (st == I2C_NACK) {
        s = "nack";
    }
    else if (st == I2C_TIMEOUT) {
        s = "timeout";
    }
    else {
        s = "bad arg";
    }
    return s;
}

static void print_reg(const char *name, uint8_t reg) {
    uint8_t value = 0U;
    enum i2c_status st = i2c_read_regs(MPU6050_ADDR, reg, &value, 1U);
    cli_print(name);
    cli_print(": ");
    if (st == I2C_OK) {
        cli_print_hex8(value);
    }
    else {
        cli_print("i2c error: ");
        cli_print(i2c_status_str(st));
    }
    cli_print("\r\n");
}

// Raw accelerometer bytes (high, low) per axis; at rest on a table Z should be
// near 0x40 0x00 (+16384 = +1 g at the default +-2 g range).
static void imu_accel_raw(void) {
    uint8_t raw[MPU6050_ACCEL_BYTES] = {0U};
    enum i2c_status st = i2c_read_regs(MPU6050_ADDR, MPU6050_ACCEL_XOUT_H, raw,
                                       MPU6050_ACCEL_BYTES);
    if (st == I2C_OK) {
        const char *const names[3] = { "ax: ", "ay: ", "az: " };
        for (size_t i = 0U; i < 3U; i++) {
            cli_print(names[i]);
            cli_print_hex8(raw[2U * i]);         // high byte
            cli_print(" ");
            cli_print_hex8(raw[(2U * i) + 1U]);  // low byte
            cli_print("\r\n");
        }
    }
    else {
        cli_print("i2c error: ");
        cli_print(i2c_status_str(st));
        cli_print("\r\n");
    }
}

static void cmd_imu(size_t argc, char *argv[]) {
    if ((argc == 2U) && (strcmp(argv[1], "whoami") == 0)) {
        print_reg("WHO_AM_I", MPU6050_WHO_AM_I);
    }
    else if ((argc == 2U) && (strcmp(argv[1], "status") == 0)) {
        print_reg("WHO_AM_I", MPU6050_WHO_AM_I);
        print_reg("PWR_MGMT_1", MPU6050_PWR_MGMT_1);
    }
    else if ((argc == 2U) && (strcmp(argv[1], "wake") == 0)) {
        enum i2c_status st = i2c_write_reg(MPU6050_ADDR, MPU6050_PWR_MGMT_1, 0x00U);
        cli_print("wake: ");
        cli_print(i2c_status_str(st));
        cli_print("\r\n");
    }
    else if ((argc == 2U) && (strcmp(argv[1], "accel") == 0)) {
        imu_accel_raw();
    }
    else {
        cli_print("usage: imu whoami | status | wake | accel\r\n");
    }
}

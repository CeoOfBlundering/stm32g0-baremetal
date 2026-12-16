//
// Created by Pars on 22.11.2026.
//

#include "commands.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "i2c.h"
#include "imu_conv.h"
#include "mcp2515.h"
#include "mpu6050.h"
#include "spi.h"
#include "uart.h"

#define FW_VERSION "stm32-baremetal 0.1.0"

#define I2C_ADDR_FIRST 0x08U  // 0x00-0x07 and 0x78-0x7F are reserved (I2C spec)
#define I2C_ADDR_LAST  0x77U

#define IMU_STATS_SAMPLES 200U

#define IMU_CALIB_SETTLE_SAMPLES 30U // ~300 ms at 100 Hz so Enter-key desk vibration dies out
#define IMU_CALIB_SAMPLES 200U // 2 s at 100 Hz

#define CAN_LOOPBACK_POLLS 100U // ~10 ms at 250 kHz SPI, well above a ~250 us CAN frame at 500 kbps

static void print_stat(const char *name, uint32_t value);
static void cmd_help(size_t argc, char *argv[]);
static void cmd_version(size_t argc, char *argv[]);
static void cmd_uart(size_t argc, char *argv[]);
static void cmd_i2c(size_t argc, char *argv[]);
static void cmd_imu(size_t argc, char *argv[]);
static void cmd_spi(size_t argc, char *argv[]);
static void cmd_can(size_t argc, char *argv[]);

const struct cli_command cli_commands[] = {
    { "help",    cmd_help,    "list commands" },
    { "version", cmd_version, "firmware version" },
    { "uart",    cmd_uart,    "uart stats: RX drop and overrun counters" },
    { "i2c",     cmd_i2c,     "i2c scan: list responding 7-bit addresses" },
    { "imu",     cmd_imu,     "imu init | read | accel | wake | sleep | stats | calib" },
    { "spi",     cmd_spi,     "spi loopback" },
    { "can",     cmd_can,     "can probe | loopback" },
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

static const char *mpu6050_status_str(enum mpu6050_status st) {
    const char *s;
    if (st == MPU6050_OK) {
        s = "ok";
    }
    else if (st == MPU6050_CLONE_ID) {
        s = "ok, but not a genuine MPU6050 (known clone ID)";
    }
    else if (st == MPU6050_UNKNOWN_ID) {
        s = "unknown WHO_AM_I, device left untouched";
    }
    else if (st == MPU6050_BUS_ERROR) {
        s = "i2c error";
    }
    else if (st == MPU6050_VERIFY_FAILED) {
        s = "register write did not stick";
    }
    else if (st == MPU6050_TIMEOUT) {
        s = "timeout";
    }
    else {
        s = "bad arg";
    }
    return s;
}

static const char *calib_status_str(enum imu_calib_status st) {
    const char *s;
    if (st == IMU_CALIB_OK) {
        s = "ok";
    }
    else if (st == IMU_CALIB_GYRO_MOVING) {
        s = "gyro moving, spread too big";
    }
    else if (st == IMU_CALIB_GYRO_OUT_OF_RANGE) {
        s = "gyro mean out of range";
    }
    else if (st == IMU_CALIB_ACCEL_MOVING) {
        s = "accel moving, spread too big";
    }
    else if (st == IMU_CALIB_ACCEL_NOT_1G) {
        s = "accel g is not 1";
    }
    else {
        s = "bad arg";
    }
    return s;
}

static void print_result(const char *what, enum mpu6050_status st) {
    cli_print(what);
    cli_print(": ");
    cli_print(mpu6050_status_str(st));
    cli_print("\r\n");
}

static void print_mg(const char *name, int32_t mg) {
    cli_print(name);
    cli_print_i32(mg);
    cli_print(" mg\r\n");
}

// "label x y z unit" on one line.
static void print_xyz(const char *label, int32_t x, int32_t y, int32_t z, const char *unit) {
    cli_print(label);
    cli_print_i32(x);
    cli_print(" ");
    cli_print_i32(y);
    cli_print(" ");
    cli_print_i32(z);
    cli_print(unit);
}

static void print_axis_stats(const char *name, const struct imu_stats *s) {
    int32_t mean = imu_stats_mean(s);
    int32_t spread = imu_stats_spread(s);
    int32_t mdps = imu_gyro_mdps_250(mean);
    cli_print(name);
    cli_print(": mean=");
    cli_print_i32(mean);
    cli_print(" min=");
    cli_print_i32(s->min);
    cli_print(" max=");
    cli_print_i32(s->max);
    cli_print(" spread=");
    cli_print_i32(spread);
    cli_print(" (");
    cli_print_i32(mdps);
    cli_print(" mdps)\r\n");
}

// One sampling instant (14-byte burst). Temperature stays in hundredths of a degree
// until a decimal print exists.
static void imu_read(void) {
    struct mpu6050_sample smp = {0};
    enum mpu6050_status st = mpu6050_read_sample(&smp);
    if (st == MPU6050_OK) {
        print_xyz("accel: ", smp.accel.ax, smp.accel.ay, smp.accel.az, " mg\r\n");
        print_xyz("gyro:  ", smp.gyro.gx, smp.gyro.gy, smp.gyro.gz, " mdps\r\n");
        cli_print("temp:  ");
        cli_print_i32(smp.temp_cdeg);
        cli_print(" cdeg\r\n");
    }
    else {
        print_result("read", st);
    }
}

static void imu_init(void) {
    uint8_t id = 0U;
    enum mpu6050_status st = mpu6050_init(&id);
    cli_print("WHO_AM_I: ");
    cli_print_hex8(id);
    cli_print("\r\n");
    print_result("init", st);
    print_stat("write retries", mpu6050_verify_retries());
}

static void imu_accel(void) {
    struct mpu6050_accel_mg a = {0};
    enum mpu6050_status st = mpu6050_read_accel_mg(&a);
    if (st == MPU6050_OK) {
        print_mg("ax: ", a.ax);
        print_mg("ay: ", a.ay);
        print_mg("az: ", a.az);
    }
    else {
        print_result("accel", st);
    }
}

static void imu_stats(void) {
    enum mpu6050_status status = MPU6050_OK;
    struct mpu6050_raw_gyro gyro = {0, 0, 0};
    struct imu_stats gx_stats;
    struct imu_stats gy_stats;
    struct imu_stats gz_stats;
    imu_stats_init(&gx_stats);
    imu_stats_init(&gy_stats);
    imu_stats_init(&gz_stats);
    for (uint32_t i = 0U; (i < IMU_STATS_SAMPLES) && (status == MPU6050_OK); i++) {
        status = mpu6050_wait_data_ready();
        if (status == MPU6050_OK) {
            status = mpu6050_read_raw_gyro(&gyro);
            if (status == MPU6050_OK) {
                imu_stats_add(&gx_stats, gyro.gx);
                imu_stats_add(&gy_stats, gyro.gy);
                imu_stats_add(&gz_stats, gyro.gz);
            }
        }
    }
    if (status == MPU6050_OK) {
        print_axis_stats("gx", &gx_stats);
        print_axis_stats("gy", &gy_stats);
        print_axis_stats("gz", &gz_stats);
    }
    else {
        print_result("stats", status);
    }
}

static void imu_calib(void) {
    enum mpu6050_status mpu_status = MPU6050_OK;
    struct imu_stats gyro[3];
    struct imu_stats accel[3];
    for (uint32_t i = 0U; i < 3U; i++) {
        imu_stats_init(&gyro[i]);
        imu_stats_init(&accel[i]);
    }
    for (uint32_t i = 0U; (i < IMU_CALIB_SETTLE_SAMPLES) && (mpu_status == MPU6050_OK); i++) {
        mpu_status = mpu6050_wait_data_ready();
    }
    for (uint32_t i = 0U; (i < IMU_CALIB_SAMPLES) && (mpu_status == MPU6050_OK); i++) {
        mpu_status = mpu6050_wait_data_ready();
        if (mpu_status == MPU6050_OK) {
            struct mpu6050_raw_sample raw = {0};
            mpu_status = mpu6050_read_raw_sample(&raw);
            if (mpu_status == MPU6050_OK) {
                imu_stats_add(&gyro[0], raw.gyro_raw.gx);
                imu_stats_add(&gyro[1], raw.gyro_raw.gy);
                imu_stats_add(&gyro[2], raw.gyro_raw.gz);
                imu_stats_add(&accel[0], raw.accel_raw.ax);
                imu_stats_add(&accel[1], raw.accel_raw.ay);
                imu_stats_add(&accel[2], raw.accel_raw.az);
            }
        }
    }
    if (mpu_status != MPU6050_OK) {
        print_result("calib", mpu_status);
    }
    else {
        enum imu_calib_status cal_status = imu_calib_check(gyro, accel);
        if (cal_status == IMU_CALIB_OK) {
            struct mpu6050_raw_gyro bias = {
                (int16_t)imu_stats_mean(&gyro[0]),
                (int16_t)imu_stats_mean(&gyro[1]),
                (int16_t)imu_stats_mean(&gyro[2])
            };
            (void)mpu6050_set_gyro_bias(&bias);
            cli_print("calib: ok\r\n");
            print_xyz("bias raw:  ", bias.gx, bias.gy, bias.gz, " counts\r\n");
            print_xyz("bias mdps: ",
                      imu_gyro_mdps_250(bias.gx),
                      imu_gyro_mdps_250(bias.gy),
                      imu_gyro_mdps_250(bias.gz),
                      " mdps\r\n");
        }
        else {
            cli_print("calib: rejected (");
            cli_print(calib_status_str(cal_status));
            cli_print(")\r\n");
        }
    }
}

static void cmd_imu(size_t argc, char *argv[]) {
    if ((argc == 2U) && (strcmp(argv[1], "init") == 0)) {
        imu_init();
    }
    else if ((argc == 2U) && (strcmp(argv[1], "read") == 0)) {
        imu_read();
    }
    else if ((argc == 2U) && (strcmp(argv[1], "accel") == 0)) {
        imu_accel();
    }
    else if ((argc == 2U) && (strcmp(argv[1], "wake") == 0)) {
        print_result("wake", mpu6050_wake());
    }
    else if ((argc == 2U) && (strcmp(argv[1], "sleep") == 0)) {
        print_result("sleep", mpu6050_sleep());
    }
    else if ((argc == 2U) && (strcmp(argv[1], "stats") == 0)) {
        imu_stats();
    }
    else if ((argc == 2U) && (strcmp(argv[1], "calib") == 0)) {
        imu_calib();
    }
    else {
        cli_print("usage: imu init | read | accel | wake | sleep | stats | calib\r\n");
    }
}

static void spi_loopback(void) {
    const uint8_t tx[5] = {0x55U, 0xAAU, 0x00U, 0xFFU, 0x42U};
    uint8_t rx[5] = {0U};
    spi_cs_low(SPI_DEV_SD);
    enum spi_status status = spi_transfer(tx, rx, sizeof(tx));
    spi_cs_high(SPI_DEV_SD);
    if (status == SPI_OK) {
        for (size_t i = 0U; i < sizeof(tx); i++) {
            cli_print_hex8(rx[i]);
            cli_print(" | ");
            cli_print_hex8(tx[i]);
            cli_print(": ");
            if (rx[i] == tx[i]) {
                cli_print("PASS\r\n");
            }
            else {
                cli_print("FAIL\r\n");
            }
        }
    }
    else {
        cli_print("spi: timeout\r\n");
    }
}

static void cmd_spi(size_t argc, char *argv[]) {
    if ((argc == 2U) && (strcmp(argv[1], "loopback") == 0)) {
        spi_loopback();
    }
    else {
        cli_print("usage: spi loopback\r\n");
    }
}

static const char *mcp2515_status_str(enum mcp2515_status st) {
    const char *s;
    if (st == MCP2515_OK) {
        s = "ok";
    }
    else if (st == MCP2515_NO_DATA) {
        s = "no data";
    }
    else if (st == MCP2515_BUS_ERROR) {
        s = "spi error";
    }
    else if (st == MCP2515_TIMEOUT) {
        s = "timeout";
    }
    else {
        s = "bad arg";
    }
    return s;
}

static void can_probe(void) {
    enum mcp2515_status st = mcp2515_reset();
    uint8_t canstat = 0U;
    uint8_t canctrl = 0U;
    if (st == MCP2515_OK) {
        st = mcp2515_read_reg(MCP2515_REG_CANSTAT, &canstat);
    }
    if (st == MCP2515_OK) {
        st = mcp2515_read_reg(MCP2515_REG_CANCTRL, &canctrl);
    }
    if (st == MCP2515_OK) {
        cli_print("CANSTAT: ");
        cli_print_hex8(canstat);
        cli_print("\r\nCANCTRL: ");
        cli_print_hex8(canctrl);
        cli_print("\r\n");
    }
    else {
        cli_print("can probe: ");
        cli_print(mcp2515_status_str(st));
        cli_print("\r\n");
    }
}

static void can_loopback(void) {
    const struct mcp2515_frame tx = {
        .id = 0x123U,
        .dlc = 4U,
        .data = {0xDEU, 0xADU, 0xBEU, 0xEFU, 0U, 0U, 0U, 0U}
    };
    struct mcp2515_frame rx = {0};
    enum mcp2515_status st = mcp2515_init(MCP2515_MODE_LOOPBACK);
    if (st == MCP2515_OK) {
        st = mcp2515_send(&tx);
    }
    if (st == MCP2515_OK) {
        st = MCP2515_NO_DATA;
        for (uint32_t i = 0U; (i < CAN_LOOPBACK_POLLS) && (st == MCP2515_NO_DATA); i++) {
            st = mcp2515_recv(&rx);
        }
    }
    if (st == MCP2515_OK) {
        bool match = (rx.id == tx.id) && (rx.dlc == tx.dlc);
        cli_print("rx id=");
        cli_print_hex8((uint8_t)(rx.id >> 8U));
        cli_print(" ");
        cli_print_hex8((uint8_t)(rx.id & 0xFFU));
        cli_print(" dlc=");
        cli_print_u32(rx.dlc);
        cli_print(" data=");
        for (uint8_t i = 0U; i < rx.dlc; i++) {
            if (rx.data[i] != tx.data[i]) {
                match = false;
            }
            cli_print_hex8(rx.data[i]);
            cli_print(" ");
        }
        cli_print(match ? "PASS\r\n" : "FAIL\r\n");
    }
    else {
        cli_print("can loopback: ");
        cli_print(mcp2515_status_str(st));
        cli_print("\r\n");
    }
}

static void cmd_can(size_t argc, char *argv[]) {
    if ((argc == 2U) && (strcmp(argv[1], "probe") == 0)) {
        can_probe();
    }
    else if ((argc == 2U) && (strcmp(argv[1], "loopback") == 0)) {
        can_loopback();
    }
    else {
        cli_print("usage: can probe | loopback\r\n");
    }
}


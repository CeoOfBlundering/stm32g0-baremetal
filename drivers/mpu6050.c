//
// MPU6050 accelerometer/gyroscope over I2C1. Register map: RM-MPU-6000A-00 rev 4.0.
//

#include "mpu6050.h"

#include <stdbool.h>
#include <stddef.h>

#include "i2c.h"
#include "imu_conv.h"

#define MPU6050_ADDR        0x68U  // AD0 low (GY-521 default)

#define REG_SMPLRT_DIV      0x19U
#define REG_CONFIG          0x1AU
#define REG_GYRO_CONFIG     0x1BU
#define REG_ACCEL_CONFIG    0x1CU
#define REG_INT_PIN_CFG     0x37U
#define REG_INT_ENABLE      0x38U
#define REG_INT_STATUS      0x3AU
#define REG_ACCEL_XOUT_H    0x3BU  // X, Y, Z: 6 bytes, high byte first
#define REG_TEMP_OUT_H      0x41U  // 2 bytes, high byte first
#define REG_GYRO_XOUT_H     0x43U  // X, Y, Z: 6 bytes, high byte first
#define REG_PWR_MGMT_1      0x6BU
#define REG_WHO_AM_I        0x75U

// Bit fields: _Pos = bit number as in the register map (rev 4.0), mask or value derived.
// INT_PIN_CFG (reg 55, 0x37), section 4.15
#define INT_RD_CLEAR_Pos    4U                         // When this bit is equal to 0, interrupt status bits
#define INT_RD_CLEAR_STATUS_ONLY    (0U << INT_RD_CLEAR_Pos)    // are cleared only by reading INT_STATUS (Register 58)

// INT_ENABLE (reg 56, 0x38), section 4.16
#define DATA_RDY_EN_Pos     0U                     // When set to 1, this bit enables the Data Ready interrupt, which occurs each
#define DATA_RDY_EN        (1U << DATA_RDY_EN_Pos) // time a write operation to all of the sensor registers has been completed

// INT_STATUS (reg 58, 0x3A), section 4.17
#define DATA_RDY_INT_Pos    0U                      // This bit automatically sets to 1 when a Data Ready interrupt is generated.
#define DATA_RDY_INT       (1U << DATA_RDY_INT_Pos) // The bit clears to 0 after the register has been read.

// PWR_MGMT_1 (reg 107, 0x6B), section 4.30
#define PWR_DEVICE_RESET_Pos 7U
#define PWR_DEVICE_RESET    (1U << PWR_DEVICE_RESET_Pos)  // clears itself when the reset is done
#define PWR_SLEEP_Pos       6U
#define PWR_SLEEP           (1U << PWR_SLEEP_Pos)  // also the reset value of the register
#define PWR_CLKSEL_Pos      0U                     // CLKSEL[2:0]
#define PWR_CLKSEL_PLL_XG   (1U << PWR_CLKSEL_Pos)  // CLKSEL = 1: PLL on the X gyro, recommended over the internal 8 MHz

#define ID_GENUINE          0x68U
#define ID_KNOWN_A          0x70U  // MPU-6500 ID, also seen on GY-521 boards
#define ID_KNOWN_B          0x72U  // this board's GY-521
#define ID_KNOWN_C          0x98U  // seen on GY-521 boards

#define SMPLRT_DIV_100HZ    9U     // 1 kHz / (1 + 9) with the low-pass filter on
// CONFIG (reg 26, 0x1A): DLPF_CFG[2:0]
#define CONFIG_DLPF_CFG_Pos 0U
#define DLPF_44HZ           (3U << CONFIG_DLPF_CFG_Pos)  // accel 44 Hz / gyro 42 Hz bandwidth, ~4.9 ms delay
// GYRO_CONFIG (reg 27, 0x1B): FS_SEL[1:0] at bits 4:3
#define GYRO_FS_SEL_Pos     3U
#define GYRO_FS_250DPS      (0U << GYRO_FS_SEL_Pos)  // FS_SEL = 0: 131 LSB per deg/s; see convert_gyro
// ACCEL_CONFIG (reg 28, 0x1C): AFS_SEL[1:0] at bits 4:3
#define ACCEL_AFS_SEL_Pos   3U
#define ACCEL_FS_2G         (0U << ACCEL_AFS_SEL_Pos)  // AFS_SEL = 0: 16384 LSB per g; see convert_accel

#define ACCEL_BYTES         6U
#define GYRO_BYTES          6U
#define TEMP_BYTES          2U
#define SAMPLE_BYTES        14U    // from ACCEL_XOUT_H: accel 0-5, temp 6-7, gyro 8-13
#define SAMPLE_TEMP_OFFSET  6U
#define SAMPLE_GYRO_OFFSET  8U
#define RESET_POLLS         1000U  // one register read each, ~0.3 ms at 100 kHz
#define VERIFY_TRIES        300U   // write + read back, ~0.7 ms each: ~200 ms at most
#define DATA_READY_POLLS    150U   // Max number of polls before timeout, ~0.35 ms per poll at 100 kHz → ~52 ms (>5× the 10 ms sample period)
#define INT_STATUS_BYTES    1U

static struct mpu6050_raw_gyro gyro_bias = {0, 0, 0};

static uint32_t verify_retries = 0U;

// The 0x70/0x72 dies read about 16 C too warm with the MPU-6050 formula and match the room
// plausibly with the MPU-6500 one (2026-11-30, no reference thermometer), so init picks
// the formula from WHO_AM_I. 0x98 is unverified and keeps the MPU-6050 formula.
static int32_t (*temp_cdeg)(int16_t raw) = imu_temp_cdeg_6050;

static enum mpu6050_status from_i2c(enum i2c_status st) {
    return (st == I2C_OK) ? MPU6050_OK : MPU6050_BUS_ERROR;
}

static enum mpu6050_status write_reg(uint8_t reg, uint8_t value) {
    return from_i2c(i2c_write_reg(MPU6050_ADDR, reg, value));
}

// Writes a register and reads it back until the value sticks. A write that is acknowledged
// but not applied (seen once right after DEVICE_RESET on this board) is retried instead of
// being ignored; a timeout (stuck bus) ends it at once.
static enum mpu6050_status write_verify(uint8_t reg, uint8_t value) {
    bool applied = false;
    enum i2c_status st = I2C_OK;
    for (uint32_t i = 0U; (i < VERIFY_TRIES) && !applied && (st != I2C_TIMEOUT); i++) {
        uint8_t back = (uint8_t)~value;
        st = i2c_write_reg(MPU6050_ADDR, reg, value);
        if (st == I2C_OK) {
            st = i2c_read_regs(MPU6050_ADDR, reg, &back, 1U);
        }
        applied = ((st == I2C_OK) && (back == value));
        if (!applied) {
            verify_retries++;
        }
    }
    enum mpu6050_status status;
    if (applied) {
        status = MPU6050_OK;
    }
    else if (st == I2C_OK) {
        status = MPU6050_VERIFY_FAILED;
    }
    else {
        status = MPU6050_BUS_ERROR;
    }
    return status;
}

static enum mpu6050_status check_id(uint8_t id) {
    enum mpu6050_status status;
    if (id == ID_GENUINE) {
        status = MPU6050_OK;
    }
    else if ((id == ID_KNOWN_A) || (id == ID_KNOWN_B) || (id == ID_KNOWN_C)) {
        status = MPU6050_CLONE_ID;
    }
    else {
        status = MPU6050_UNKNOWN_ID;
    }
    return status;
}

// The register map gives no reset time, so poll DEVICE_RESET until it clears. The device
// may NACK while it resets, so a NACK means "try again"; a timeout (stuck bus) ends it.
static enum mpu6050_status reset_device(void) {
    enum mpu6050_status status = write_reg(REG_PWR_MGMT_1, PWR_DEVICE_RESET);
    if (status == MPU6050_OK) {
        bool done = false;
        enum i2c_status st = I2C_NACK;
        for (uint32_t i = 0U; (i < RESET_POLLS) && !done && (st != I2C_TIMEOUT); i++) {
            uint8_t pwr = PWR_DEVICE_RESET;
            st = i2c_read_regs(MPU6050_ADDR, REG_PWR_MGMT_1, &pwr, 1U);
            if (st == I2C_OK) {
                done = ((pwr & PWR_DEVICE_RESET) == 0U);
            }
        }
        status = done ? MPU6050_OK : MPU6050_BUS_ERROR;
    }
    return status;
}

static enum mpu6050_status configure(void) {
    enum mpu6050_status status = write_verify(REG_SMPLRT_DIV, SMPLRT_DIV_100HZ);
    if (status == MPU6050_OK) {
        status = write_verify(REG_CONFIG, DLPF_44HZ);
    }
    if (status == MPU6050_OK) {
        status = write_verify(REG_GYRO_CONFIG, GYRO_FS_250DPS);
    }
    if (status == MPU6050_OK) {
        status = write_verify(REG_ACCEL_CONFIG, ACCEL_FS_2G);
    }
    if (status == MPU6050_OK) {
        status = write_verify(REG_INT_PIN_CFG, INT_RD_CLEAR_STATUS_ONLY);
    }
    if (status == MPU6050_OK) {
        status = write_verify(REG_INT_ENABLE, DATA_RDY_EN);
    }
    return status;
}

enum mpu6050_status mpu6050_init(uint8_t *who_am_i) {
    uint8_t id = 0U;
    verify_retries = 0U;
    enum mpu6050_status status = from_i2c(i2c_read_regs(MPU6050_ADDR, REG_WHO_AM_I, &id, 1U));
    if (who_am_i != NULL) {
        *who_am_i = id;
    }
    if (status == MPU6050_OK) {
        enum mpu6050_status id_status = check_id(id);
        temp_cdeg = ((id == ID_KNOWN_A) || (id == ID_KNOWN_B)) ? imu_temp_cdeg_6500
                                                               : imu_temp_cdeg_6050;
        if (id_status != MPU6050_UNKNOWN_ID) {
            status = reset_device();
            if (status == MPU6050_OK) {
                status = mpu6050_wake();
            }
            if (status == MPU6050_OK) {
                status = configure();
            }
            if (status == MPU6050_OK) {
                struct mpu6050_raw_gyro bias = {0, 0, 0};
                status = mpu6050_set_gyro_bias(&bias);
            }
            if (status == MPU6050_OK) {
                status = id_status;  // report a clone only once everything else worked
            }
        }
        else {
            status = MPU6050_UNKNOWN_ID;
        }
    }
    return status;
}

enum mpu6050_status mpu6050_wake(void) {
    return write_verify(REG_PWR_MGMT_1, PWR_CLKSEL_PLL_XG);
}

enum mpu6050_status mpu6050_sleep(void) {
    return write_verify(REG_PWR_MGMT_1, PWR_SLEEP | PWR_CLKSEL_PLL_XG);
}

static void decode_raw_accel(const uint8_t *b, struct mpu6050_raw_accel *a) {
    a->ax = imu_be16(b[0], b[1]);
    a->ay = imu_be16(b[2], b[3]);
    a->az = imu_be16(b[4], b[5]);
}

static void decode_raw_gyro(const uint8_t *b, struct mpu6050_raw_gyro *g) {
    g->gx = imu_be16(b[0], b[1]);
    g->gy = imu_be16(b[2], b[3]);
    g->gz = imu_be16(b[4], b[5]);
}

static int16_t decode_raw_temp(const uint8_t *b) {
    return imu_be16(b[0], b[1]);
}

// The conversion must match ACCEL_FS_2G.
static void convert_accel(const struct mpu6050_raw_accel *raw, struct mpu6050_accel_mg *out) {
    out->ax = imu_accel_mg_2g(raw->ax);
    out->ay = imu_accel_mg_2g(raw->ay);
    out->az = imu_accel_mg_2g(raw->az);
}

// The conversion must match GYRO_FS_250DPS.
static void convert_gyro(const struct mpu6050_raw_gyro *raw, struct mpu6050_gyro_mdps *out) {
    out->gx = imu_gyro_mdps_250((int32_t)raw->gx - (int32_t)gyro_bias.gx);
    out->gy = imu_gyro_mdps_250((int32_t)raw->gy - (int32_t)gyro_bias.gy);
    out->gz = imu_gyro_mdps_250((int32_t)raw->gz - (int32_t)gyro_bias.gz);
}

enum mpu6050_status mpu6050_read_raw_sample(struct mpu6050_raw_sample *out) {
    enum mpu6050_status status = MPU6050_BAD_ARG;
    if (out != NULL) {
        uint8_t raw[SAMPLE_BYTES] = {0U};
        status = from_i2c(i2c_read_regs(MPU6050_ADDR, REG_ACCEL_XOUT_H, raw, SAMPLE_BYTES));
        if (status == MPU6050_OK) {
            decode_raw_accel(&raw[0], &out->accel_raw);
            out->temp_raw = decode_raw_temp(&raw[SAMPLE_TEMP_OFFSET]);
            decode_raw_gyro(&raw[SAMPLE_GYRO_OFFSET], &out->gyro_raw);
        }
    }
    return status;
}

enum mpu6050_status mpu6050_read_sample(struct mpu6050_sample *out) {
    enum mpu6050_status status = MPU6050_BAD_ARG;
    if (out != NULL) {
        struct mpu6050_raw_sample raw = {0};
        status = mpu6050_read_raw_sample(&raw);
        if (status == MPU6050_OK) {
            convert_accel(&raw.accel_raw, &out->accel);
            out->temp_cdeg = temp_cdeg(raw.temp_raw);
            convert_gyro(&raw.gyro_raw, &out->gyro);
        }
    }
    return status;
}

enum mpu6050_status mpu6050_read_accel_mg(struct mpu6050_accel_mg *out) {
    enum mpu6050_status status = MPU6050_BAD_ARG;
    if (out != NULL) {
        struct mpu6050_raw_accel raw = {0};
        status = mpu6050_read_raw_accel(&raw);
        if (status == MPU6050_OK) {
            convert_accel(&raw, out);
        }
    }
    return status;
}

enum mpu6050_status mpu6050_read_gyro_mdps(struct mpu6050_gyro_mdps *out) {
    enum mpu6050_status status = MPU6050_BAD_ARG;
    if (out != NULL) {
        struct mpu6050_raw_gyro raw = {0};
        status = mpu6050_read_raw_gyro(&raw);
        if (status == MPU6050_OK) {
            convert_gyro(&raw, out);
        }
    }
    return status;
}

enum mpu6050_status mpu6050_read_temp_cdeg(int32_t *out) {
    enum mpu6050_status status = MPU6050_BAD_ARG;
    if (out != NULL) {
        uint8_t raw[TEMP_BYTES] = {0U};
        status = from_i2c(i2c_read_regs(MPU6050_ADDR, REG_TEMP_OUT_H, raw, TEMP_BYTES));
        if (status == MPU6050_OK) {
            *out = temp_cdeg(decode_raw_temp(raw));
        }
    }
    return status;
}

uint32_t mpu6050_verify_retries(void) {
    return verify_retries;
}

enum mpu6050_status mpu6050_read_raw_accel(struct mpu6050_raw_accel *out) {
    enum mpu6050_status status = MPU6050_BAD_ARG;
    if (out != NULL) {
        uint8_t raw[ACCEL_BYTES] = {0U};
        status = from_i2c(i2c_read_regs(MPU6050_ADDR, REG_ACCEL_XOUT_H, raw, ACCEL_BYTES));
        if (status == MPU6050_OK) {
            decode_raw_accel(raw, out);
        }
    }
    return status;
}

enum mpu6050_status mpu6050_read_raw_gyro(struct mpu6050_raw_gyro *out) {
    enum mpu6050_status status = MPU6050_BAD_ARG;
    if (out != NULL) {
        uint8_t raw[GYRO_BYTES] = {0U};
        status = from_i2c(i2c_read_regs(MPU6050_ADDR, REG_GYRO_XOUT_H, raw, GYRO_BYTES));
        if (status == MPU6050_OK) {
            decode_raw_gyro(raw, out);
        }
    }
    return status;
}

enum mpu6050_status mpu6050_set_gyro_bias(const struct mpu6050_raw_gyro *bias) {
    enum mpu6050_status status = MPU6050_BAD_ARG;
    if (bias != NULL) {
        status = MPU6050_OK;
        gyro_bias = *bias;
    }
    return status;
}

enum mpu6050_status mpu6050_get_gyro_bias(struct mpu6050_raw_gyro *out) {
    enum mpu6050_status status = MPU6050_BAD_ARG;
    if (out != NULL) {
        status = MPU6050_OK;
        *out = gyro_bias;
    }
    return status;
}

enum mpu6050_status mpu6050_wait_data_ready(void) {
    enum mpu6050_status status = MPU6050_TIMEOUT;
    enum i2c_status st = I2C_OK;
    bool ready = false;
    for (uint32_t i = 0U; (i < DATA_READY_POLLS) && (!ready) && (st == I2C_OK); i++) {
        uint8_t raw[INT_STATUS_BYTES] = {0U};
        st = i2c_read_regs(MPU6050_ADDR, REG_INT_STATUS, raw, INT_STATUS_BYTES);
        if ((st == I2C_OK) && ((raw[0] & DATA_RDY_INT) != 0U)) {
            ready = true;
        }
    }
    if (ready) {
        status = MPU6050_OK;
    }
    else if (st != I2C_OK) {
        status = MPU6050_BUS_ERROR;
    }
    else {
        status = MPU6050_TIMEOUT;
    }
    return status;
}

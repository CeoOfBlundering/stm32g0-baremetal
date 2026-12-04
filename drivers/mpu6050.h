//
// MPU6050 accelerometer/gyroscope over I2C1. Register map: RM-MPU-6000A-00 rev 4.0.
//

#ifndef STM32_BAREMETAL_MPU6050_H
#define STM32_BAREMETAL_MPU6050_H

#include <stdint.h>

enum mpu6050_status {
    MPU6050_OK,
    MPU6050_CLONE_ID,    // known non-genuine die: configured and working, treat data with care
    MPU6050_UNKNOWN_ID,  // not a known ID: the device is left untouched
    MPU6050_BUS_ERROR,   // I2C NACK or timeout
    MPU6050_VERIFY_FAILED, // a register write was acknowledged but never read back
    MPU6050_BAD_ARG,
    MPU6050_TIMEOUT
};

struct mpu6050_raw_accel {
    int16_t ax;
    int16_t ay;
    int16_t az;
};

// Same axes in milli-g. A separate type so counts and mg cannot be mixed up.
struct mpu6050_accel_mg {
    int32_t ax;
    int32_t ay;
    int32_t az;
};

// Raw angular rate
struct mpu6050_raw_gyro {
    int16_t gx;
    int16_t gy;
    int16_t gz;
};

// Angular rate in milli-degrees per second.
struct mpu6050_gyro_mdps {
    int32_t gx;
    int32_t gy;
    int32_t gz;
};

struct mpu6050_raw_sample {
    struct mpu6050_raw_accel accel_raw;
    int16_t temp_raw;
    struct mpu6050_raw_gyro gyro_raw;
};

// One sampling instant: accelerometer, gyroscope and die temperature.
struct mpu6050_sample {
    struct mpu6050_accel_mg accel;
    struct mpu6050_gyro_mdps gyro;
    int32_t temp_cdeg;  // hundredths of a degree C: 2534 = 25.34 C
};

// Identity check, device reset, wake, configuration: +-2 g, +-250 deg/s, 100 Hz,
// 44 Hz low-pass. who_am_i may be NULL.
enum mpu6050_status mpu6050_init(uint8_t *who_am_i);
enum mpu6050_status mpu6050_wake(void);
enum mpu6050_status mpu6050_sleep(void);

// Standard read: one 14-byte burst, so all values come from the same sampling instant
// (register map rev 4.0, section 4.18).
enum mpu6050_status mpu6050_read_raw_sample(struct mpu6050_raw_sample *out);
enum mpu6050_status mpu6050_read_sample(struct mpu6050_sample *out);

// Single reads. Called one after another, they may come from different samples.
enum mpu6050_status mpu6050_read_raw_accel(struct mpu6050_raw_accel *out);
enum mpu6050_status mpu6050_read_accel_mg(struct mpu6050_accel_mg *out);
enum mpu6050_status mpu6050_read_raw_gyro(struct mpu6050_raw_gyro *out);
enum mpu6050_status mpu6050_read_gyro_mdps(struct mpu6050_gyro_mdps *out);
enum mpu6050_status mpu6050_read_temp_cdeg(int32_t *out);

// Gyro zero-rate bias in raw counts; subtracted before scaling in read_sample/read_gyro_mdps
// and reset to zero on mpu6050_init. Raw reads remain unbiased.
enum mpu6050_status mpu6050_set_gyro_bias(const struct mpu6050_raw_gyro *bias);
enum mpu6050_status mpu6050_get_gyro_bias(struct mpu6050_raw_gyro *out);

// Extra write attempts the last verified writes needed (diagnostics).
uint32_t mpu6050_verify_retries(void);

enum mpu6050_status mpu6050_wait_data_ready(void);

#endif //STM32_BAREMETAL_MPU6050_H

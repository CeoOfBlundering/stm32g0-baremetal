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
    MPU6050_BAD_ARG
};

struct mpu6050_raw {
    int16_t ax;
    int16_t ay;
    int16_t az;
};

// Same axes in milli-g. A separate type so counts and mg cannot be mixed up.
struct mpu6050_mg {
    int32_t ax;
    int32_t ay;
    int32_t az;
};

// Identity check, device reset, wake, configuration: +-2 g, +-250 deg/s, 100 Hz,
// 44 Hz low-pass. who_am_i may be NULL.
enum mpu6050_status mpu6050_init(uint8_t *who_am_i);
enum mpu6050_status mpu6050_wake(void);
enum mpu6050_status mpu6050_sleep(void);
enum mpu6050_status mpu6050_read_accel(struct mpu6050_raw *out);
enum mpu6050_status mpu6050_read_accel_mg(struct mpu6050_mg *out);

// Extra write attempts the last verified writes needed (diagnostics).
uint32_t mpu6050_verify_retries(void);

#endif //STM32_BAREMETAL_MPU6050_H

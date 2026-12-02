//
// IMU conversions: pure integer math, no hardware access, unit-tested on the PC
// (tests/test_imu_conv.c). The Cortex-M0+ has no FPU, so results are integers in
// milli-units (mg) instead of float g.
//

#ifndef STM32_BAREMETAL_IMU_CONV_H
#define STM32_BAREMETAL_IMU_CONV_H

#include <stdint.h>

#define IMU_STATS_MAX_SAMPLES 65535U
#define IMU_ACCEL_2G_COUNTS_PER_G 16384  // MPU6050 AFS_SEL = 0 (+-2 g)
#define IMU_GYRO_250_COUNTS_PER_DPS 131  // MPU6050 FS_SEL = 0 (+-250 deg/s)

struct imu_stats {
    int16_t min;
    int16_t max;
    int32_t sum;
    uint32_t count;
};

// Two bytes, high byte first, two's complement -> signed 16-bit value.
int16_t imu_be16(uint8_t hi, uint8_t lo);

// Accelerometer count at +-2 g -> milli-g, rounded to nearest (halves away from zero).
// The range is in the name so a different AFS_SEL cannot use it by mistake.
int32_t imu_accel_mg_2g(int16_t raw);

// Gyroscope count at +-250 deg/s -> milli-degrees per second, rounded to nearest.
int32_t imu_gyro_mdps_250(int16_t raw);

// Temperature count -> hundredths of a degree C (2534 = 25.34 C), rounded to nearest.
// MPU-6050 (register map rev 4.0, section 4.19): C = raw / 340 + 36.53.
int32_t imu_temp_cdeg_6050(int16_t raw);
// MPU-6500 family: C = raw / 333.87 + 21 (room-temperature offset taken as 0).
int32_t imu_temp_cdeg_6500(int16_t raw);

void imu_stats_init(struct imu_stats *s);

void imu_stats_add(struct imu_stats *s, int16_t sample);

int32_t imu_stats_mean(const struct imu_stats *s);

int32_t imu_stats_spread(const struct imu_stats *s);

#endif //STM32_BAREMETAL_IMU_CONV_H

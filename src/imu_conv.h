//
// IMU conversions: pure integer math, no hardware access, unit-tested on the PC
// (tests/test_imu_conv.c). The Cortex-M0+ has no FPU, so results are integers in
// milli-units (mg) instead of float g.
//

#ifndef STM32_BAREMETAL_IMU_CONV_H
#define STM32_BAREMETAL_IMU_CONV_H

#include <stdint.h>

#define IMU_STATS_MAX_SAMPLES       65535U // 65535 * 32768 < INT32_MAX, keeps int32_t sum overflow-free
#define IMU_ACCEL_2G_COUNTS_PER_G   16384  // MPU6050 AFS_SEL = 0 (+-2 g)
#define IMU_GYRO_250_COUNTS_PER_DPS 131    // MPU6050 FS_SEL = 0 (+-250 deg/s)

// Stillness and datasheet ZRO bounds for gyro bias calibration (+-250 deg/s, +-2 g).
#define IMU_CALIB_GYRO_MAX_SPREAD   131    // 1.0 deg/s: above desk noise (~35), below taps/motion
#define IMU_CALIB_GYRO_MAX_MEAN     2620   // 20 deg/s: MPU-6050 ZRO tolerance (PS-MPU-6000A-00 §6.1)
#define IMU_CALIB_ACCEL_MAX_SPREAD  819    // ~0.05 g: above quiet noise (<0.01 g), catches bumps
#define IMU_CALIB_ACCEL_MIN_G       ((IMU_ACCEL_2G_COUNTS_PER_G * 85) / 100)  // 0.85 g (-15% margin)
#define IMU_CALIB_ACCEL_MIN_SQ      ((int64_t)IMU_CALIB_ACCEL_MIN_G * (int64_t)IMU_CALIB_ACCEL_MIN_G)
#define IMU_CALIB_ACCEL_MAX_G       ((IMU_ACCEL_2G_COUNTS_PER_G * 115) / 100) // 1.15 g (+15% margin)
#define IMU_CALIB_ACCEL_MAX_SQ      ((int64_t)IMU_CALIB_ACCEL_MAX_G * (int64_t)IMU_CALIB_ACCEL_MAX_G)

struct imu_stats {
    int16_t min;
    int16_t max;
    int32_t sum;
    uint32_t count;
};

enum imu_calib_status {
    IMU_CALIB_OK,
    IMU_CALIB_BAD_ARG,
    IMU_CALIB_GYRO_MOVING,
    IMU_CALIB_GYRO_OUT_OF_RANGE,
    IMU_CALIB_ACCEL_MOVING,
    IMU_CALIB_ACCEL_NOT_1G
};

// Two bytes, high byte first, two's complement -> signed 16-bit value.
int16_t imu_be16(uint8_t hi, uint8_t lo);

// Accelerometer count at +-2 g -> milli-g, rounded to nearest (halves away from zero).
// The range is in the name so a different AFS_SEL cannot use it by mistake.
int32_t imu_accel_mg_2g(int16_t raw);

// Gyroscope count at +-250 deg/s -> milli-degrees per second, rounded to nearest.
int32_t imu_gyro_mdps_250(int32_t raw);

// Temperature count -> hundredths of a degree C (2534 = 25.34 C), rounded to nearest.
// MPU-6050 (register map rev 4.0, section 4.19): C = raw / 340 + 36.53.
int32_t imu_temp_cdeg_6050(int16_t raw);
// MPU-6500 family: C = raw / 333.87 + 21 (room-temperature offset taken as 0).
int32_t imu_temp_cdeg_6500(int16_t raw);

// Streaming 1-axis raw sample statistics (O(1) RAM, capped at IMU_STATS_MAX_SAMPLES).
void imu_stats_init(struct imu_stats *s);
void imu_stats_add(struct imu_stats *s, int16_t sample);
int32_t imu_stats_mean(const struct imu_stats *s);
int32_t imu_stats_spread(const struct imu_stats *s);

// Validates 3-axis gyro + accel stats for stillness, ZRO range, and ~1 g magnitude
// (orientation-independent via squared magnitude, no FPU/sqrt).
enum imu_calib_status imu_calib_check(const struct imu_stats gyro[3],
                                      const struct imu_stats accel[3]);

#endif //STM32_BAREMETAL_IMU_CONV_H

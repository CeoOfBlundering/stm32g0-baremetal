//
// IMU conversions: pure integer math, see imu_conv.h.
//

#include "imu_conv.h"

#include <stddef.h>

// Converting a uint16_t above 32767 to int16_t is implementation-defined before C23;
// GCC (the only compiler here) wraps modulo 2^16, which gives two's complement.
int16_t imu_be16(uint8_t hi, uint8_t lo) {
    return (int16_t)(((uint16_t)hi << 8U) | lo);
}

// den > 0. C division truncates toward zero, so add or subtract half first.
static int32_t div_round(int32_t num, int32_t den) {
    int32_t half = den / 2;
    return (num >= 0) ? ((num + half) / den) : ((num - half) / den);
}

// |raw| * 1000 <= 32 768 000, well inside int32_t.
int32_t imu_accel_mg_2g(int16_t raw) {
    return div_round((int32_t)raw * 1000, IMU_ACCEL_2G_COUNTS_PER_G);
}

// Accepts raw - bias (|raw| <= 65 535); |raw| * 1000 <= 65 535 000, well inside int32_t.
int32_t imu_gyro_mdps_250(int32_t raw) {
    return div_round(raw * 1000, IMU_GYRO_250_COUNTS_PER_DPS);
}

// 36.53 C is exactly 3653 hundredths, so the offset is added after rounding.
int32_t imu_temp_cdeg_6050(int16_t raw) {
    return div_round((int32_t)raw * 100, 340) + 3653;
}

// raw * 100 / 333.87 = raw * 10000 / 33387; |raw| * 10000 <= 327 680 000 fits int32_t.
int32_t imu_temp_cdeg_6500(int16_t raw) {
    return div_round((int32_t)raw * 10000, 33387) + 2100;
}

void imu_stats_init(struct imu_stats *s) {
    if (s != NULL) {
        s->min = 0;
        s->max = 0;
        s->sum = 0;
        s->count = 0U;
    }
}

void imu_stats_add(struct imu_stats *s, int16_t sample) {
    if ((s != NULL) && (s->count < IMU_STATS_MAX_SAMPLES)) {
        if (s->count == 0U) {
            s->min = sample;
            s->max = sample;
        }
        else {
            if (sample < s->min) {
                s->min = sample;
            }
            if (sample > s->max) {
                s->max = sample;
            }
        }
        s->sum += (int32_t)sample;
        s->count++;
    }
}

int32_t imu_stats_mean(const struct imu_stats *s) {
    int32_t result = 0;
    if ((s != NULL) && (s->count != 0U)) {
        result = div_round(s->sum, (int32_t)s->count);
    }
    return result;
}

int32_t imu_stats_spread(const struct imu_stats *s) {
    int32_t result = 0;
    if ((s != NULL) && (s->count != 0U)) {
        result = (int32_t)s->max - (int32_t)s->min;
    }
    return result;
}

enum imu_calib_status imu_calib_check(const struct imu_stats gyro[3],
                                      const struct imu_stats accel[3]) {
    enum imu_calib_status status = IMU_CALIB_OK;
    if ((gyro != NULL) && (accel != NULL)) {
        int64_t accel_mag_sq = 0;
        for (uint8_t i = 0U; (i < 3U) && (status == IMU_CALIB_OK); i++) {
            int32_t g_mean = imu_stats_mean(&gyro[i]);
            if ((gyro[i].count == 0U) || (accel[i].count == 0U)) {
                status = IMU_CALIB_BAD_ARG;
            }
            else if (imu_stats_spread(&gyro[i]) > IMU_CALIB_GYRO_MAX_SPREAD) {
                status = IMU_CALIB_GYRO_MOVING;
            }
            else if ((g_mean > IMU_CALIB_GYRO_MAX_MEAN) || (g_mean < -IMU_CALIB_GYRO_MAX_MEAN)) {
                status = IMU_CALIB_GYRO_OUT_OF_RANGE;
            }
            else if (imu_stats_spread(&accel[i]) > IMU_CALIB_ACCEL_MAX_SPREAD) {
                status = IMU_CALIB_ACCEL_MOVING;
            }
            else {
                int64_t ai = imu_stats_mean(&accel[i]);
                accel_mag_sq += (ai * ai);
            }
        }
        if (status == IMU_CALIB_OK) {
            if ((IMU_CALIB_ACCEL_MIN_SQ > accel_mag_sq) || (accel_mag_sq > IMU_CALIB_ACCEL_MAX_SQ)) {
                status = IMU_CALIB_ACCEL_NOT_1G;
            }
        }
    }
    else {
        status = IMU_CALIB_BAD_ARG;
    }
    return status;
}

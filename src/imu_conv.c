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

// |raw| * 1000 <= 32 768 000, well inside int32_t.
int32_t imu_gyro_mdps_250(int16_t raw) {
    return div_round((int32_t)raw * 1000, IMU_GYRO_250_COUNTS_PER_DPS);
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
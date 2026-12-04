// Host-side unit tests for the IMU conversions (src/imu_conv.c). PC only, not part of the
// firmware.
//
// Build and run from the repository root (one command, split here for width):
//   gcc -std=c11 -g -Wall -Wextra -Werror -Wshadow -Wconversion
//       -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc src/imu_conv.c tests/test_imu_conv.c -o test_imu_conv
//   ./test_imu_conv
// Exit code is non-zero if any test fails.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "imu_conv.h"

static int failures;
static int tests;

static void check_be16(const char *name, uint8_t hi, uint8_t lo, int16_t expected) {
    int16_t got = imu_be16(hi, lo);
    tests++;
    if (got == expected) {
        printf("be16: %-28s PASS\n", name);
    }
    else {
        printf("be16: %-28s FAIL (got %d, expected %d)\n", name, got, expected);
        failures++;
    }
}

static void check_mg(const char *name, int16_t raw, int32_t expected) {
    int32_t got = imu_accel_mg_2g(raw);
    tests++;
    if (got == expected) {
        printf("mg:   %-28s PASS\n", name);
    }
    else {
        printf("mg:   %-28s FAIL (got %ld, expected %ld)\n", name, (long)got, (long)expected);
        failures++;
    }
}

static void check_conv(const char *kind, const char *name, int32_t got, int32_t expected) {
    tests++;
    if (got == expected) {
        printf("%-6s %-27s PASS\n", kind, name);
    }
    else {
        printf("%-6s %-27s FAIL (got %ld, expected %ld)\n", kind, name, (long)got, (long)expected);
        failures++;
    }
}

static void check_stats(const char *name, const int16_t *samples, size_t n,
                        int32_t exp_mean, int16_t exp_min, int16_t exp_max, int32_t exp_spread) {
    struct imu_stats s;
    imu_stats_init(&s);
    for (size_t i = 0U; i < n; i++) {
        imu_stats_add(&s, samples[i]);
    }
    int32_t mean = imu_stats_mean(&s);
    int32_t spread = imu_stats_spread(&s);
    tests++;
    if ((s.count == (uint32_t)n) && (mean == exp_mean) &&
        (s.min == exp_min) && (s.max == exp_max) && (spread == exp_spread)) {
        printf("stats: %-27s PASS\n", name);
    }
    else {
        printf("stats: %-27s FAIL (count=%lu mean=%ld min=%d max=%d spread=%ld)\n",
               name, (unsigned long)s.count, (long)mean, s.min, s.max, (long)spread);
        failures++;
    }
}

static struct imu_stats make_axis(int16_t lo, int16_t hi) {
    struct imu_stats s;
    imu_stats_init(&s);
    imu_stats_add(&s, lo);
    imu_stats_add(&s, hi);
    return s;
}

static void check_calib(const char *name,
                        const struct imu_stats gyro[3],
                        const struct imu_stats accel[3],
                        enum imu_calib_status expected) {
    enum imu_calib_status got = imu_calib_check(gyro, accel);
    tests++;
    if (got == expected) {
        printf("calib: %-27s PASS\n", name);
    }
    else {
        printf("calib: %-27s FAIL (got %d, expected %d)\n", name, (int)got, (int)expected);
        failures++;
    }
}

int main(void) {
    // Byte order and two's complement, including both ends of the range
    check_be16("zero",                   0x00U, 0x00U, 0);
    check_be16("+1 g at +-2 g",          0x40U, 0x00U, 16384);
    check_be16("largest positive",       0x7FU, 0xFFU, 32767);
    check_be16("smallest (only top bit)",0x80U, 0x00U, -32768);
    check_be16("minus one",              0xFFU, 0xFFU, -1);
    check_be16("bench az, chip down",    0xBFU, 0x40U, -16576);
    check_be16("low byte only",          0x00U, 0xFFU, 255);

    // Counts -> mg at +-2 g, rounding to nearest, symmetric around zero
    check_mg("zero",                     0, 0);
    check_mg("+1 g",                     16384, 1000);
    check_mg("-1 g",                     -16384, -1000);
    check_mg("bench az -16576",          -16576, -1012);
    check_mg("largest positive",         32767, 2000);
    check_mg("smallest",                 -32768, -2000);
    check_mg("8 counts = 0.49 mg",       8, 0);
    check_mg("9 counts = 0.55 mg",       9, 1);
    check_mg("-9 counts = -0.55 mg",     -9, -1);


    // Counts -> mdps at +-250 deg/s (131 counts per deg/s)
    check_conv("dps:", "zero",              imu_gyro_mdps_250(0), 0);
    check_conv("dps:", "+1 deg/s",          imu_gyro_mdps_250(131), 1000);
    check_conv("dps:", "-1 deg/s",          imu_gyro_mdps_250(-131), -1000);
    check_conv("dps:", "1 count = 7.6 mdps", imu_gyro_mdps_250(1), 8);
    check_conv("dps:", "-1 count",          imu_gyro_mdps_250(-1), -8);
    check_conv("dps:", "largest positive",  imu_gyro_mdps_250(32767), 250130);
    check_conv("dps:", "smallest",          imu_gyro_mdps_250(-32768), -250137);

    // MPU-6050 temperature: hundredths of a degree C (raw / 340 + 36.53)
    check_conv("temp:", "zero = 36.53 C",   imu_temp_cdeg_6050(0), 3653);
    check_conv("temp:", "+1 C",             imu_temp_cdeg_6050(340), 3753);
    check_conv("temp:", "room 25.00 C",     imu_temp_cdeg_6050(-3920), 2500);
    check_conv("temp:", "1 count rounds down", imu_temp_cdeg_6050(1), 3653);
    check_conv("temp:", "2 counts round up", imu_temp_cdeg_6050(2), 3654);
    check_conv("temp:", "largest positive", imu_temp_cdeg_6050(32767), 13290);
    check_conv("temp:", "smallest",         imu_temp_cdeg_6050(-32768), -5985);

    // MPU-6500 family temperature: raw / 333.87 + 21
    check_conv("t6500:", "zero = 21.00 C",    imu_temp_cdeg_6500(0), 2100);
    check_conv("t6500:", "+1 C (334 counts)", imu_temp_cdeg_6500(334), 2200);
    check_conv("t6500:", "bench raw 1584",    imu_temp_cdeg_6500(1584), 2574);
    check_conv("t6500:", "largest positive",  imu_temp_cdeg_6500(32767), 11914);
    check_conv("t6500:", "smallest",          imu_temp_cdeg_6500(-32768), -7715);

    // Streaming axis stats: mean (rounded), min, max, spread
    check_stats("empty (0 samples)", NULL, 0U, 0, 0, 0, 0);

    const int16_t s_single[] = { -50 };
    check_stats("single negative", s_single, 1U, -50, -50, -50, 0);

    const int16_t s_all_neg[] = { -16380, -16384, -16388 };
    check_stats("all negative (Z accel)", s_all_neg, 3U, -16384, -16388, -16380, 8);

    const int16_t s_pos_half[] = { 1, 2 };
    check_stats("positive .5 rounds away", s_pos_half, 2U, 2, 1, 2, 1);

    const int16_t s_neg_half[] = { -1, -2 };
    check_stats("negative -0.5 rounds away", s_neg_half, 2U, -2, -2, -1, 1);

    const int16_t s_full_scale[] = { -32768, 32767 };
    check_stats("full-scale spread", s_full_scale, 2U, -1, -32768, 32767, 65535);

    int16_t s_batch[200];
    for (size_t i = 0U; i < 200U; i++) {
        s_batch[i] = ((i % 2U) == 0U) ? (int16_t)-255 : (int16_t)-245;
    }
    check_stats("200-sample batch", s_batch, 200U, -250, -255, -245, 10);

    imu_stats_init(NULL);
    imu_stats_add(NULL, 42);
    check_conv("stats:", "NULL mean = 0",   imu_stats_mean(NULL), 0);
    check_conv("stats:", "NULL spread = 0", imu_stats_spread(NULL), 0);

    // Calibration stillness and ZRO validation (imu_calib_check)
    const struct imu_stats ok_g[3] = {
        make_axis(-268, -237), make_axis(-35, 0), make_axis(64, 91)
    };
    const struct imu_stats ok_a[3] = {
        make_axis(-20, 20), make_axis(-20, 20), make_axis(-16600, -16550)
    };
    check_calib("still desk (chip down)", ok_g, ok_a, IMU_CALIB_OK);

    const struct imu_stats tilted_a[3] = {
        make_axis(9459, 9459), make_axis(9459, 9459), make_axis(-9459, -9459)
    };
    check_calib("tilted 1 g orientation", ok_g, tilted_a, IMU_CALIB_OK);

    const struct imu_stats edge_g[3] = {
        make_axis(-2620, -2620), make_axis(2620, 2620), make_axis(0, 131)
    };
    const struct imu_stats edge_a[3] = {
        make_axis(0, 0), make_axis(0, 0), make_axis(-16384 - 409, -16384 + 410)
    };
    check_calib("exact max bounds ok", edge_g, edge_a, IMU_CALIB_OK);

    check_calib("NULL gyro", NULL, ok_a, IMU_CALIB_BAD_ARG);
    check_calib("NULL accel", ok_g, NULL, IMU_CALIB_BAD_ARG);

    struct imu_stats empty_g[3] = { ok_g[0], ok_g[1], ok_g[2] };
    imu_stats_init(&empty_g[2]);
    check_calib("empty gyro axis", empty_g, ok_a, IMU_CALIB_BAD_ARG);

    const struct imu_stats moving_g[3] = {
        ok_g[0], make_axis(0, 132), ok_g[2]
    };
    check_calib("gyro spread > 131", moving_g, ok_a, IMU_CALIB_GYRO_MOVING);

    const struct imu_stats hi_g[3] = {
        make_axis(2621, 2621), ok_g[1], ok_g[2]
    };
    check_calib("gyro mean > +2620", hi_g, ok_a, IMU_CALIB_GYRO_OUT_OF_RANGE);

    const struct imu_stats lo_g[3] = {
        ok_g[0], ok_g[1], make_axis(-2621, -2621)
    };
    check_calib("gyro mean < -2620", lo_g, ok_a, IMU_CALIB_GYRO_OUT_OF_RANGE);

    const struct imu_stats moving_a[3] = {
        ok_a[0], ok_a[1], make_axis(-16800, -15980)
    };
    check_calib("accel spread > 819", ok_g, moving_a, IMU_CALIB_ACCEL_MOVING);

    const struct imu_stats low_a[3] = {
        make_axis(0, 0), make_axis(0, 0), make_axis(13100, 13100)
    };
    check_calib("accel mag < 0.85 g", ok_g, low_a, IMU_CALIB_ACCEL_NOT_1G);

    const struct imu_stats full_a[3] = {
        make_axis(-32768, -32768), make_axis(-32768, -32768), make_axis(-32768, -32768)
    };
    check_calib("accel full-scale (no UB)", ok_g, full_a, IMU_CALIB_ACCEL_NOT_1G);

    printf("\n%s (%d tests, %d failing)\n", (failures == 0) ? "ALL PASS" : "FAILURES", tests, failures);
    return (failures == 0) ? 0 : 1;
}

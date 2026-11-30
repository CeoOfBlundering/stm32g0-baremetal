// Host-side unit tests for the IMU conversions (src/imu_conv.c). PC only, not part of the
// firmware.
//
// Build and run from the repository root (one command, split here for width):
//   gcc -std=c11 -g -Wall -Wextra -Werror -Wshadow -Wconversion
//       -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc src/imu_conv.c tests/test_imu_conv.c -o test_imu_conv
//   ./test_imu_conv
// Exit code is non-zero if any test fails.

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

    printf("\n%s (%d tests, %d failing)\n", (failures == 0) ? "ALL PASS" : "FAILURES", tests, failures);
    return (failures == 0) ? 0 : 1;
}

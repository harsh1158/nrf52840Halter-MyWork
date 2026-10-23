#include <string.h>

#include "test_harness.h"

#include "halter/util/crc32.h"
#include "halter/util/raw24.h"

static void test_crc32_check_value(void)
{
    const uint8_t s[] = "123456789";
    CHECK_EQ(halter_crc32(s, 9), 0xCBF43926u);
}

static void test_crc32_empty(void)
{
    CHECK_EQ(halter_crc32(NULL, 0), 0x00000000u);
}

static void test_crc32_known_vectors(void)
{
    const uint8_t a[] = "a";
    const uint8_t fox[] = "The quick brown fox jumps over the lazy dog";
    uint8_t zeros[32];
    memset(zeros, 0, sizeof(zeros));
    CHECK_EQ(halter_crc32(a, 1), 0xE8B7BE43u);
    CHECK_EQ(halter_crc32(fox, sizeof(fox) - 1), 0x414FA339u);
    CHECK_EQ(halter_crc32(zeros, sizeof(zeros)), 0x190A55ADu);
}

static void test_crc32_incremental_matches_oneshot(void)
{
    const uint8_t s[] = "123456789";
    uint32_t c = halter_crc32_update(HALTER_CRC32_INIT, s, 4);
    c = halter_crc32_update(c, s + 4, 5);
    CHECK_EQ(~c, 0xCBF43926u);
}

static void test_raw24_round_trip_edges(void)
{
    const int32_t values[] = {0, 1, -1, 2, -2, 0x7FFF, -0x8000, 0x123456, -0x123456,
                              HALTER_RAW24_MAX, HALTER_RAW24_MIN};
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
        uint8_t b[3];
        CHECK_EQ(halter_raw24_encode(values[i], b), HALTER_OK);
        CHECK_EQ((uint32_t)halter_raw24_decode(b), (uint32_t)values[i]);
    }
}

static void test_raw24_byte_layout(void)
{
    uint8_t b[3];
    CHECK_EQ(halter_raw24_encode(-1, b), HALTER_OK);
    CHECK(b[0] == 0xFF && b[1] == 0xFF && b[2] == 0xFF);
    CHECK_EQ(halter_raw24_encode(HALTER_RAW24_MIN, b), HALTER_OK);
    CHECK(b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x80);
    CHECK_EQ(halter_raw24_encode(0x123456, b), HALTER_OK);
    CHECK(b[0] == 0x56 && b[1] == 0x34 && b[2] == 0x12);
}

static void test_raw24_rejects_out_of_range(void)
{
    uint8_t b[3] = {0xAA, 0xAA, 0xAA};
    CHECK_EQ(halter_raw24_encode(HALTER_RAW24_MAX + 1, b), HALTER_ERR_ARG);
    CHECK_EQ(halter_raw24_encode(HALTER_RAW24_MIN - 1, b), HALTER_ERR_ARG);
    CHECK(b[0] == 0xAA && b[1] == 0xAA && b[2] == 0xAA);
    CHECK_EQ(halter_raw24_encode(0, NULL), HALTER_ERR_ARG);
}

static void test_raw24_decode_all_sign_boundaries(void)
{
    const uint8_t max[3] = {0xFF, 0xFF, 0x7F};
    const uint8_t min[3] = {0x00, 0x00, 0x80};
    CHECK_EQ((uint32_t)halter_raw24_decode(max), (uint32_t)HALTER_RAW24_MAX);
    CHECK_EQ((uint32_t)halter_raw24_decode(min), (uint32_t)HALTER_RAW24_MIN);
}

int main(void)
{
    RUN(test_crc32_check_value);
    RUN(test_crc32_empty);
    RUN(test_crc32_known_vectors);
    RUN(test_crc32_incremental_matches_oneshot);
    RUN(test_raw24_round_trip_edges);
    RUN(test_raw24_byte_layout);
    RUN(test_raw24_rejects_out_of_range);
    RUN(test_raw24_decode_all_sign_boundaries);
    return TEST_RESULT();
}

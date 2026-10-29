/* Device configuration GET/SET (keys 0x0001, 0x0002, 0x0005, 0x00F0) and record. */
#include <string.h>

#include "test_harness.h"

#include "halter/app/config.h"
#include "halter/flash/page.h"
#include "halter/util/le.h"

static const halter_profile_in_t k_base = {.page_size = 4096, .pages_per_block = 64,
                                           .ecg_blocks = 4080, .stall_us = 30000};
static const halter_config_t k_default = {.version = 5, .lead_mode = 1, .period_ns = 3750000};

static halter_profile_t profile_of(const halter_config_t *c)
{
    halter_profile_in_t in;
    halter_profile_t p;
    halter_config_profile_in(c, &k_base, &in);
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_OK);
    return p;
}

/* SET request with one period entry and/or one lead entry. */
static size_t set_req(uint8_t *b, uint32_t expected, int lead, uint32_t period_ns)
{
    halter_put_le32(b, expected);
    halter_put_le16(b + 6, 0);
    size_t pos = 8;
    uint16_t n = 0;
    if (lead >= 0) {
        halter_put_le16(b + pos, HALTER_CFG_KEY_LEAD_MODE);
        b[pos + 2] = 1;
        b[pos + 3] = (uint8_t)lead;
        pos += 4;
        n++;
    }
    if (period_ns != 0u) {
        halter_put_le16(b + pos, HALTER_CFG_KEY_SAMPLE_PERIOD_NS);
        b[pos + 2] = 4;
        halter_put_le32(b + pos + 3, period_ns);
        pos += 7;
        n++;
    }
    halter_put_le16(b + 4, n);
    return pos;
}

static void test_get_all(void)
{
    halter_profile_t p = profile_of(&k_default);
    CHECK_EQ(p.period_us, 3750);
    uint8_t req[2] = {0, 0}, out[HALTER_CONFIG_RESULT_MAX];
    size_t n = 0;
    CHECK_EQ(halter_config_get(&k_default, &p, req, 2, out, sizeof(out), &n), HALTER_CFG_OK);
    static const uint8_t expect[] = {
        5, 0, 0, 0, 4, 0, 0, 0,                   /* version 5, 4 entries */
        0x01, 0x00, 1, 1,                         /* lead_mode 1 */
        0x02, 0x00, 4, 0x70, 0x38, 0x39, 0x00,    /* 3,750,000 ns */
        0x05, 0x00, 4, 0x00, 0x00, 0xF3, 0x00,    /* ADCMAX 0xF30000 */
        0xF0, 0x00, 4, 5, 0, 0, 0,                /* config_version */
    };
    CHECK_EQ(n, sizeof(expect));
    CHECK(memcmp(out, expect, sizeof(expect)) == 0);
}

static void test_get_selected_and_errors(void)
{
    halter_profile_t p = profile_of(&k_default);
    uint8_t out[HALTER_CONFIG_RESULT_MAX];
    size_t n = 0;
    uint8_t one[4] = {1, 0, 0x05, 0x00};
    CHECK_EQ(halter_config_get(&k_default, &p, one, 4, out, sizeof(out), &n), HALTER_CFG_OK);
    CHECK_EQ(n, 15);
    CHECK_EQ(halter_get_le32(out + 11), 0xF30000u);
    uint8_t unknown[4] = {1, 0, 0x10, 0x00}; /* registry key without behavior yet */
    CHECK_EQ(halter_config_get(&k_default, &p, unknown, 4, out, sizeof(out), &n),
             HALTER_CFG_INVALID_ARGUMENT);
    uint8_t dup[6] = {2, 0, 1, 0, 1, 0};
    CHECK_EQ(halter_config_get(&k_default, &p, dup, 6, out, sizeof(out), &n),
             HALTER_CFG_INVALID_ARGUMENT);
    CHECK_EQ(halter_config_get(&k_default, &p, one, 3, out, sizeof(out), &n), HALTER_CFG_BAD_LENGTH);
    CHECK_EQ(halter_config_get(&k_default, &p, one, 1, out, sizeof(out), &n), HALTER_CFG_BAD_LENGTH);
}

static void test_set_period(void)
{
    uint8_t b[32];
    halter_config_t next;
    halter_profile_t np;
    size_t len = set_req(b, 5, -1, 2500000); /* 400 SPS */
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len, &next, &np), HALTER_CFG_OK);
    CHECK_EQ(next.version, 6);
    CHECK_EQ(next.period_ns, 2500000);
    CHECK_EQ(next.lead_mode, 1);
    CHECK_EQ(np.period_us, 2500);
    CHECK_EQ(np.afe.adcmax, 0x800000u);
    CHECK_EQ(np.staging_frames, 12);

    len = set_req(b, 5, 1, 3750000); /* both keys, back to default */
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len, &next, &np), HALTER_CFG_OK);
    CHECK_EQ(next.version, 6);
}

static void test_set_rejections(void)
{
    uint8_t b[40];
    halter_config_t next = {0};
    halter_profile_t np;
    size_t len;

    len = set_req(b, 5, -1, 4000000); /* 250 SPS: not exact on the ADS1293 */
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len, &next, &np),
             HALTER_CFG_INVALID_ARGUMENT);
    len = set_req(b, 5, -1, 781250); /* 1280 SPS: exact but 781.25 us */
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len, &next, &np),
             HALTER_CFG_INVALID_ARGUMENT);
    len = set_req(b, 5, 2, 0); /* three lead not validated */
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len, &next, &np),
             HALTER_CFG_INVALID_ARGUMENT);
    len = set_req(b, 5, 0, 0);
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len, &next, &np),
             HALTER_CFG_INVALID_ARGUMENT);
    len = set_req(b, 5, -1, 2500000);
    CHECK_EQ(halter_config_set(&k_default, &k_base, true, b, len, &next, &np),
             HALTER_CFG_INVALID_STATE); /* session active */
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len, &next, &np), HALTER_CFG_OK);
    len = set_req(b, 4, -1, 2500000);
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len, &next, &np),
             HALTER_CFG_VERSION_MISMATCH);
    len = set_req(b, 5, -1, 2500000);
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len - 1u, &next, &np),
             HALTER_CFG_BAD_LENGTH);
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, 7, &next, &np), HALTER_CFG_BAD_LENGTH);
    len = set_req(b, 5, -1, 0); /* no entries */
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len, &next, &np),
             HALTER_CFG_INVALID_ARGUMENT);

    /* Read-only key, and a duplicate key. */
    len = set_req(b, 5, 1, 0);
    halter_put_le16(b + 8, HALTER_CFG_KEY_CONFIG_VERSION);
    b[10] = 1;
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len, &next, &np),
             HALTER_CFG_INVALID_ARGUMENT);
    len = set_req(b, 5, 1, 0);
    memcpy(b + len, b + 8, 4);
    halter_put_le16(b + 4, 2);
    CHECK_EQ(halter_config_set(&k_default, &k_base, false, b, len + 4u, &next, &np),
             HALTER_CFG_INVALID_ARGUMENT);
}

static void test_record(void)
{
    halter_config_t c = {.version = 0x01020304u, .lead_mode = 1, .period_ns = 2500000}, d;
    uint8_t b[HALTER_CONFIG_RECORD_SIZE];
    halter_config_encode(&c, b);
    static const uint8_t expect[] = {1, 1, 0, 0, 4, 3, 2, 1, 0xA0, 0x25, 0x26, 0x00};
    CHECK(memcmp(b, expect, sizeof(expect)) == 0);
    CHECK_EQ(halter_config_decode(&d, b, sizeof(b)), HALTER_OK);
    CHECK_EQ(d.version, c.version);
    CHECK_EQ(d.period_ns, 2500000);
    CHECK_EQ(halter_config_decode(&d, b, sizeof(b) - 1u), HALTER_ERR_FORMAT);
    b[1] = 2;
    CHECK_EQ(halter_config_decode(&d, b, sizeof(b)), HALTER_ERR_FORMAT);
    b[1] = 1;
    b[0] = 2;
    CHECK_EQ(halter_config_decode(&d, b, sizeof(b)), HALTER_ERR_FORMAT);
}

int main(void)
{
    RUN(test_get_all);
    RUN(test_get_selected_and_errors);
    RUN(test_set_period);
    RUN(test_set_rejections);
    RUN(test_record);
    return TEST_RESULT();
}

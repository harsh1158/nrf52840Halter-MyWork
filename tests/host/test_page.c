#include <stdio.h>
#include <string.h>

#include "test_harness.h"

#include "halter/util/crc32.h"
#include "halter/util/le.h"
#include "halter/flash/page.h"
#include "halter/util/raw24.h"

static uint8_t g_golden[HALTER_PAGE_SIZE];

static int load_golden(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", HALTER_GOLDEN_DIR, name);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    size_t n = fread(g_golden, 1, sizeof(g_golden), f);
    fclose(f);
    return n == HALTER_PAGE_SIZE;
}

/* Recompute the CRC after a deliberate mutation, so the field check is what fails. */
static void reseal(uint8_t *p)
{
    halter_put_le32(p + HALTER_PAGE_CRC_OFFSET, halter_crc32(p, HALTER_PAGE_CRC_OFFSET));
}

static void pack_samples(const int32_t *v, size_t n, uint8_t *out)
{
    for (size_t i = 0; i < n; i++) {
        (void)halter_raw24_encode(v[i], out + 3 * i);
    }
}

/* Header and data matching tools/gen_page_golden.py "page_ecg_1lead.bin". */
static const int32_t k_ecg1_samples[5] = {0, 1, -1, HALTER_RAW24_MAX, HALTER_RAW24_MIN};
static const halter_event_t k_ecg1_events[2] = {{0x0204, 2, 3}, {0x0201, 4, 0x01}};

static halter_page_header_t ecg1_header(void)
{
    halter_page_header_t h;
    memset(&h, 0, sizeof(h));
    h.page_type = HALTER_PAGE_TYPE_ECG;
    h.lead_mode = HALTER_LEAD_ONE;
    h.encoding = HALTER_ENCODING_RAW24;
    h.status = 0x19;
    h.battery_percent = 87;
    h.flash_good_percent = 99;
    h.page_sequence = 0x1234;
    h.sample_count = 5;
    h.session_id = 0xA1B2C3D4u;
    h.epoch_seconds = 0x6A2F1E00u;
    h.epoch_ms = 250;
    h.event_count = 2;
    h.accel_x = -100;
    h.accel_y = 200;
    h.accel_z = -16384;
    h.missed_count = 3;
    return h;
}

static void test_golden_ecg_1lead_encode(void)
{
    CHECK(load_golden("page_ecg_1lead.bin"));
    halter_page_header_t h = ecg1_header();
    uint8_t samples[15];
    pack_samples(k_ecg1_samples, 5, samples);
    uint8_t out[HALTER_PAGE_SIZE];
    CHECK_EQ(halter_page_encode(&h, samples, sizeof(samples), k_ecg1_events, out, sizeof(out)),
             HALTER_OK);
    CHECK(memcmp(out, g_golden, HALTER_PAGE_SIZE) == 0);
}

static void test_golden_ecg_1lead_decode(void)
{
    CHECK(load_golden("page_ecg_1lead.bin"));
    halter_page_header_t h;
    const uint8_t *s = NULL;
    size_t len = 0;
    CHECK_EQ(halter_page_decode(g_golden, sizeof(g_golden), &h, &s, &len), HALTER_OK);
    halter_page_header_t want = ecg1_header();
    CHECK(memcmp(&h, &want, sizeof(h)) == 0);
    CHECK_EQ(len, 15);
    for (unsigned i = 0; i < 5; i++) {
        CHECK_EQ((uint32_t)halter_raw24_decode(s + 3 * i), (uint32_t)k_ecg1_samples[i]);
    }
    halter_event_t ev;
    CHECK_EQ(halter_page_get_event(g_golden, &h, 0, &ev), HALTER_OK);
    CHECK(ev.code == 0x0204 && ev.time_ref == 2 && ev.data == 3);
    CHECK_EQ(halter_page_get_event(g_golden, &h, 1, &ev), HALTER_OK);
    CHECK(ev.code == 0x0201 && ev.time_ref == 4 && ev.data == 1);
    CHECK_EQ(halter_page_get_event(g_golden, &h, 2, &ev), HALTER_ERR_ARG);
}

static void test_golden_ecg_3lead(void)
{
    CHECK(load_golden("page_ecg_3lead.bin"));
    halter_page_header_t h;
    memset(&h, 0, sizeof(h));
    h.page_type = HALTER_PAGE_TYPE_ECG;
    h.lead_mode = HALTER_LEAD_THREE;
    h.encoding = HALTER_ENCODING_RAW24;
    h.status = 0x10;
    h.battery_percent = 50;
    h.flash_good_percent = 100;
    h.page_sequence = 1;
    h.sample_count = 2;
    h.session_id = 7;
    h.epoch_seconds = 1;
    const int32_t v[6] = {1, -2, 3, -4194304, 4194303, 0};
    uint8_t samples[18];
    pack_samples(v, 6, samples);
    uint8_t out[HALTER_PAGE_SIZE];
    CHECK_EQ(halter_page_encode(&h, samples, sizeof(samples), NULL, out, sizeof(out)),
             HALTER_OK);
    CHECK(memcmp(out, g_golden, HALTER_PAGE_SIZE) == 0);

    halter_page_header_t d;
    const uint8_t *s = NULL;
    size_t len = 0;
    CHECK_EQ(halter_page_decode(g_golden, sizeof(g_golden), &d, &s, &len), HALTER_OK);
    CHECK(memcmp(&d, &h, sizeof(d)) == 0);
    CHECK_EQ(len, 18);
    CHECK_EQ(halter_page_channels(d.lead_mode), 3);
}

static void test_golden_event_page(void)
{
    CHECK(load_golden("page_event.bin"));
    halter_page_header_t h;
    memset(&h, 0, sizeof(h));
    h.page_type = HALTER_PAGE_TYPE_EVENT;
    h.status = 0x10;
    h.battery_percent = HALTER_PERCENT_UNKNOWN;
    h.flash_good_percent = HALTER_PERCENT_UNKNOWN;
    h.page_sequence = 0xFFFF;
    h.event_count = 3;
    h.first_event_sequence = 0x01020304u;
    const halter_event_t ev[3] = {
        {0x0801, 0, 0x00010000u}, {0x0802, 0, 4}, {0x0701, 10, 0xA1B2C3D4u}};
    uint8_t out[HALTER_PAGE_SIZE];
    CHECK_EQ(halter_page_encode(&h, NULL, 0, ev, out, sizeof(out)), HALTER_OK);
    CHECK(memcmp(out, g_golden, HALTER_PAGE_SIZE) == 0);

    halter_page_header_t d;
    const uint8_t *s = NULL;
    size_t len = 99;
    CHECK_EQ(halter_page_decode(g_golden, sizeof(g_golden), &d, &s, &len), HALTER_OK);
    CHECK(memcmp(&d, &h, sizeof(d)) == 0);
    CHECK_EQ(len, 0);
}

static void test_geometry_constants(void)
{
    CHECK_EQ(HALTER_PAGE_BODY_SIZE, 4056);
    CHECK_EQ(HALTER_PAGE_MAX_EVENTS, 507);
    /* Spec section 3.1: frames per full page with no events. */
    CHECK_EQ(HALTER_PAGE_BODY_SIZE / 3, 1352);
    CHECK_EQ(HALTER_PAGE_BODY_SIZE / 9, 450);
}

static void test_full_pages(void)
{
    static uint8_t samples[HALTER_PAGE_BODY_SIZE];
    memset(samples, 0x5A, sizeof(samples));
    halter_page_header_t h = ecg1_header();
    h.event_count = 0;
    h.missed_count = 0;
    uint8_t out[HALTER_PAGE_SIZE];
    const uint8_t *s = NULL;
    size_t len = 0;
    halter_page_header_t d;

    h.sample_count = 1352; /* 4056 bytes: body exactly full */
    CHECK_EQ(halter_page_encode(&h, samples, 4056, NULL, out, sizeof(out)), HALTER_OK);
    CHECK_EQ(halter_page_decode(out, sizeof(out), &d, &s, &len), HALTER_OK);
    h.sample_count = 1353;
    CHECK_EQ(halter_page_encode(&h, samples, 4059, NULL, out, sizeof(out)), HALTER_ERR_LENGTH);

    /* 1351 frames (4053 B) leave 3 bytes: no room for one event. */
    h.sample_count = 1351;
    h.event_count = 1;
    const halter_event_t ev = {0x0201, 0, 1};
    CHECK_EQ(halter_page_encode(&h, samples, 4053, &ev, out, sizeof(out)), HALTER_ERR_LENGTH);
    h.sample_count = 1349; /* 4047 B + 8 B event = 4055 */
    CHECK_EQ(halter_page_encode(&h, samples, 4047, &ev, out, sizeof(out)), HALTER_OK);
    CHECK_EQ(halter_page_decode(out, sizeof(out), &d, &s, &len), HALTER_OK);

    /* Event page with the maximum 507 events. */
    static halter_event_t many[HALTER_PAGE_MAX_EVENTS];
    for (unsigned i = 0; i < HALTER_PAGE_MAX_EVENTS; i++) {
        many[i].code = 0x0801;
        many[i].time_ref = (uint16_t)i;
        many[i].data = i;
    }
    halter_page_header_t e;
    memset(&e, 0, sizeof(e));
    e.page_type = HALTER_PAGE_TYPE_EVENT;
    e.battery_percent = 10;
    e.flash_good_percent = 10;
    e.event_count = 255; /* u8 limit is below 507 */
    CHECK_EQ(halter_page_encode(&e, NULL, 0, many, out, sizeof(out)), HALTER_OK);
    CHECK_EQ(halter_page_decode(out, sizeof(out), &d, &s, &len), HALTER_OK);
    CHECK_EQ(d.event_count, 255);
}

typedef struct {
    const char *name;
    size_t offset;
    uint8_t value;
    halter_status_t expected;
} mutation_t;

static void test_rejects_field_mutations(void)
{
    /* Each mutation is resealed so the specific field rule must catch it. */
    const mutation_t m[] = {
        {"magic", 0, 0x00, HALTER_ERR_FORMAT},
        {"version", 2, 2, HALTER_ERR_UNSUPPORTED},
        {"page_type 0", 3, 0, HALTER_ERR_FORMAT},
        {"page_type 3", 3, 3, HALTER_ERR_FORMAT},
        {"lead_mode 0", 4, 0x10, HALTER_ERR_FORMAT},
        {"lead_mode 3", 4, 0x13, HALTER_ERR_FORMAT},
        {"mode reserved bit", 4, 0x15, HALTER_ERR_FORMAT},
        {"encoding 2", 4, 0x21, HALTER_ERR_UNSUPPORTED},
        {"encoding 0", 4, 0x01, HALTER_ERR_UNSUPPORTED},
        {"status bit 7", 5, 0x99, HALTER_ERR_FORMAT},
        {"battery 101", 6, 101, HALTER_ERR_FORMAT},
        {"flash 200", 7, 200, HALTER_ERR_FORMAT},
        {"sample_count 0", 10, 0, HALTER_ERR_FORMAT},
        {"sample_count 4 (event past samples)", 10, 4, HALTER_ERR_FORMAT},
        {"epoch_ms 1000", 21, 0x03, HALTER_ERR_FORMAT}, /* 0x03FA = 1018 */
        {"event_count 3", 22, 3, HALTER_ERR_FORMAT},
        {"event_count 1", 22, 1, HALTER_ERR_FORMAT},
        {"reserved byte 23", 23, 1, HALTER_ERR_FORMAT},
        {"missed_count 4", 30, 4, HALTER_ERR_FORMAT},
        {"fill byte", 100, 0x00, HALTER_ERR_FORMAT},
        {"gap event time_ref past samples", 4080 - 6, 5, HALTER_ERR_FORMAT},
        {"event code 0", 4080, 0, HALTER_ERR_FORMAT},
    };
    for (size_t i = 0; i < sizeof(m) / sizeof(m[0]); i++) {
        CHECK(load_golden("page_ecg_1lead.bin"));
        if (m[i].offset == 4080) {
            g_golden[4080] = 0;
            g_golden[4081] = 0;
        } else {
            g_golden[m[i].offset] = m[i].value;
        }
        reseal(g_golden);
        halter_page_header_t h;
        const uint8_t *s = NULL;
        size_t len = 0;
        halter_status_t st = halter_page_decode(g_golden, sizeof(g_golden), &h, &s, &len);
        if (st != m[i].expected) {
            fprintf(stderr, "mutation '%s': got %d, expected %d\n", m[i].name, (int)st,
                    (int)m[i].expected);
        }
        CHECK_EQ(st, m[i].expected);
    }
}

static void test_rejects_integrity_failures(void)
{
    halter_page_header_t h;
    const uint8_t *s = NULL;
    size_t len = 0;

    /* Any single bit flip in the CRC-covered area is caught. */
    for (size_t off = 0; off < HALTER_PAGE_CRC_OFFSET; off += 97) {
        CHECK(load_golden("page_ecg_1lead.bin"));
        g_golden[off] ^= 0x01;
        halter_status_t st = halter_page_decode(g_golden, sizeof(g_golden), &h, &s, &len);
        CHECK(st == HALTER_ERR_CRC || st == HALTER_ERR_SIGNATURE);
    }

    CHECK(load_golden("page_ecg_1lead.bin"));
    g_golden[4092] ^= 0x80; /* CRC field itself */
    CHECK_EQ(halter_page_decode(g_golden, sizeof(g_golden), &h, &s, &len), HALTER_ERR_CRC);

    CHECK(load_golden("page_ecg_1lead.bin"));
    g_golden[4088] = 0x00; /* signature */
    reseal(g_golden);
    CHECK_EQ(halter_page_decode(g_golden, sizeof(g_golden), &h, &s, &len), HALTER_ERR_SIGNATURE);

    CHECK(load_golden("page_ecg_1lead.bin"));
    g_golden[4090] ^= 0x01; /* sequence echo */
    reseal(g_golden);
    CHECK_EQ(halter_page_decode(g_golden, sizeof(g_golden), &h, &s, &len), HALTER_ERR_SIGNATURE);
}

static void test_erased_truncated_and_args(void)
{
    static uint8_t blank[HALTER_PAGE_SIZE];
    memset(blank, 0xFF, sizeof(blank));
    halter_page_header_t h;
    const uint8_t *s = NULL;
    size_t len = 0;
    CHECK_EQ(halter_page_decode(blank, sizeof(blank), &h, &s, &len), HALTER_ERR_ERASED);

    blank[2000] = 0xFE; /* torn program: not erased, not valid */
    CHECK_EQ(halter_page_decode(blank, sizeof(blank), &h, &s, &len), HALTER_ERR_SIGNATURE);

    CHECK(load_golden("page_ecg_1lead.bin"));
    CHECK_EQ(halter_page_decode(g_golden, HALTER_PAGE_SIZE - 1, &h, &s, &len),
             HALTER_ERR_LENGTH);
    CHECK_EQ(halter_page_decode(NULL, HALTER_PAGE_SIZE, &h, &s, &len), HALTER_ERR_ARG);
    CHECK_EQ(halter_page_decode(g_golden, HALTER_PAGE_SIZE, NULL, &s, &len), HALTER_ERR_ARG);

    halter_page_header_t e = ecg1_header();
    uint8_t samples[15] = {0};
    uint8_t out[HALTER_PAGE_SIZE];
    CHECK_EQ(halter_page_encode(&e, samples, 15, k_ecg1_events, out, 4095), HALTER_ERR_ARG);
    CHECK_EQ(halter_page_encode(&e, samples, 14, k_ecg1_events, out, sizeof(out)),
             HALTER_ERR_LENGTH);
    CHECK_EQ(halter_page_encode(&e, samples, 15, NULL, out, sizeof(out)), HALTER_ERR_ARG);
}

static void test_encode_rejects_invalid_headers(void)
{
    uint8_t samples[15] = {0};
    uint8_t out[HALTER_PAGE_SIZE];

    halter_page_header_t h = ecg1_header();
    h.missed_count = 2; /* gap events total 3 */
    CHECK_EQ(halter_page_encode(&h, samples, 15, k_ecg1_events, out, sizeof(out)),
             HALTER_ERR_FORMAT);

    h = ecg1_header();
    h.first_event_sequence = 1; /* EVENT-only field on an ECG page */
    CHECK_EQ(halter_page_encode(&h, samples, 15, k_ecg1_events, out, sizeof(out)),
             HALTER_ERR_FORMAT);

    halter_page_header_t e;
    memset(&e, 0, sizeof(e));
    e.page_type = HALTER_PAGE_TYPE_EVENT;
    e.accel_x = 1; /* ECG-only field on an EVENT page */
    CHECK_EQ(halter_page_encode(&e, NULL, 0, NULL, out, sizeof(out)), HALTER_ERR_FORMAT);

    e.accel_x = 0;
    e.event_count = 1;
    const halter_event_t gap = {HALTER_EVENT_ACQUISITION_GAP, 0, 1};
    CHECK_EQ(halter_page_encode(&e, NULL, 0, &gap, out, sizeof(out)), HALTER_ERR_FORMAT);

    h = ecg1_header();
    const halter_event_t zero_gap[2] = {{HALTER_EVENT_ACQUISITION_GAP, 0, 0}, {0x0201, 0, 1}};
    h.missed_count = 0;
    CHECK_EQ(halter_page_encode(&h, samples, 15, zero_gap, out, sizeof(out)), HALTER_ERR_FORMAT);
}

int main(void)
{
    RUN(test_golden_ecg_1lead_encode);
    RUN(test_golden_ecg_1lead_decode);
    RUN(test_golden_ecg_3lead);
    RUN(test_golden_event_page);
    RUN(test_geometry_constants);
    RUN(test_full_pages);
    RUN(test_rejects_field_mutations);
    RUN(test_rejects_integrity_failures);
    RUN(test_erased_truncated_and_args);
    RUN(test_encode_rejects_invalid_headers);
    return TEST_RESULT();
}

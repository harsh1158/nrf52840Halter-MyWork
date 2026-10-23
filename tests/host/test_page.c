#include <stdio.h>
#include <string.h>

#include "test_harness.h"

#include "halter/flash/nand_geometry.h"
#include "halter/flash/page.h"
#include "halter/util/crc32.h"
#include "halter/util/le.h"
#include "halter/util/raw24.h"

/* Every test runs once per page size; g_ps is the size under test. */
static uint32_t g_ps;
static const char *g_suffix;
static uint8_t g_golden[HALTER_NAND_PAGE_SIZE_MAX];
static uint8_t g_out[HALTER_NAND_PAGE_SIZE_MAX];

static int load_golden(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s%s.bin", HALTER_GOLDEN_DIR, name, g_suffix);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    size_t n = fread(g_golden, 1, sizeof(g_golden), f);
    fclose(f);
    return n == g_ps;
}

/* Recompute the CRC after a deliberate mutation, so the field check is what fails. */
static void reseal(uint8_t *p)
{
    halter_put_le32(p + HALTER_PAGE_CRC_OFFSET(g_ps), halter_crc32(p, HALTER_PAGE_CRC_OFFSET(g_ps)));
}

static halter_status_t decode(const uint8_t *p, halter_page_header_t *h, size_t *len)
{
    const uint8_t *s = NULL;
    return halter_page_decode(p, g_ps, h, &s, len);
}

static void pack_samples(const int32_t *v, size_t n, uint8_t *out)
{
    for (size_t i = 0; i < n; i++) {
        (void)halter_raw24_encode(v[i], out + 3 * i);
    }
}

/* Header and data matching tools/gen_page_golden.py "page_ecg_1lead". */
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
    CHECK(load_golden("page_ecg_1lead"));
    halter_page_header_t h = ecg1_header();
    uint8_t samples[15];
    pack_samples(k_ecg1_samples, 5, samples);
    CHECK_EQ(halter_page_encode(&h, samples, sizeof(samples), k_ecg1_events, g_out, g_ps),
             HALTER_OK);
    CHECK(memcmp(g_out, g_golden, g_ps) == 0);
}

static void test_golden_ecg_1lead_decode(void)
{
    CHECK(load_golden("page_ecg_1lead"));
    halter_page_header_t h;
    const uint8_t *s = NULL;
    size_t len = 0;
    CHECK_EQ(halter_page_decode(g_golden, g_ps, &h, &s, &len), HALTER_OK);
    halter_page_header_t want = ecg1_header();
    CHECK(memcmp(&h, &want, sizeof(h)) == 0);
    CHECK_EQ(len, 15);
    for (unsigned i = 0; i < 5; i++) {
        CHECK_EQ((uint32_t)halter_raw24_decode(s + 3 * i), (uint32_t)k_ecg1_samples[i]);
    }
    halter_event_t ev;
    CHECK_EQ(halter_page_get_event(g_golden, g_ps, &h, 0, &ev), HALTER_OK);
    CHECK(ev.code == 0x0204 && ev.time_ref == 2 && ev.data == 3);
    CHECK_EQ(halter_page_get_event(g_golden, g_ps, &h, 1, &ev), HALTER_OK);
    CHECK(ev.code == 0x0201 && ev.time_ref == 4 && ev.data == 1);
    CHECK_EQ(halter_page_get_event(g_golden, g_ps, &h, 2, &ev), HALTER_ERR_ARG);
}

static void test_golden_ecg_3lead(void)
{
    CHECK(load_golden("page_ecg_3lead"));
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
    CHECK_EQ(halter_page_encode(&h, samples, sizeof(samples), NULL, g_out, g_ps), HALTER_OK);
    CHECK(memcmp(g_out, g_golden, g_ps) == 0);

    halter_page_header_t d;
    size_t len = 0;
    CHECK_EQ(decode(g_golden, &d, &len), HALTER_OK);
    CHECK(memcmp(&d, &h, sizeof(d)) == 0);
    CHECK_EQ(len, 18);
    CHECK_EQ(halter_page_channels(d.lead_mode), 3);
}

static void test_golden_event_page(void)
{
    CHECK(load_golden("page_event"));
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
    CHECK_EQ(halter_page_encode(&h, NULL, 0, ev, g_out, g_ps), HALTER_OK);
    CHECK(memcmp(g_out, g_golden, g_ps) == 0);

    halter_page_header_t d;
    size_t len = 99;
    CHECK_EQ(decode(g_golden, &d, &len), HALTER_OK);
    CHECK(memcmp(&d, &h, sizeof(d)) == 0);
    CHECK_EQ(len, 0);
}

static void test_geometry(void)
{
    CHECK_EQ(HALTER_PAGE_BODY_SIZE(g_ps), g_ps - 40u);
    CHECK_EQ(halter_page_max_frames(g_ps, HALTER_LEAD_ONE), (g_ps - 40u) / 3u);
    CHECK_EQ(halter_page_max_frames(g_ps, HALTER_LEAD_THREE), (g_ps - 40u) / 9u);
    CHECK_EQ(halter_page_max_frames(g_ps, 0), 0);
    if (g_ps == 4096u) {
        /* Spec section 3.1 values for the fitted part. */
        CHECK_EQ(halter_page_max_frames(g_ps, HALTER_LEAD_ONE), 1352);
        CHECK_EQ(halter_page_max_frames(g_ps, HALTER_LEAD_THREE), 450);
    }
}

static void test_page_size_validation(void)
{
    CHECK(halter_page_size_valid(2048));
    CHECK(halter_page_size_valid(4096));
    CHECK(halter_page_size_valid(16384));
    CHECK(!halter_page_size_valid(1024));
    CHECK(!halter_page_size_valid(32768));
    CHECK(!halter_page_size_valid(4095));
    CHECK(!halter_page_size_valid(0));
    CHECK_EQ(halter_page_max_frames(4095, HALTER_LEAD_ONE), 0);

    const halter_nand_geometry_t as5f = HALTER_NAND_GEOMETRY_AS5F38G04SND;
    const halter_nand_geometry_t g2k = HALTER_NAND_GEOMETRY_TEST_2K;
    CHECK(halter_nand_geometry_valid(&as5f));
    CHECK(halter_nand_geometry_valid(&g2k));
    halter_nand_geometry_t bad = as5f;
    bad.min_good_blocks = bad.block_count + 1u;
    CHECK(!halter_nand_geometry_valid(&bad));
    bad = as5f;
    bad.pages_per_block = 63;
    CHECK(!halter_nand_geometry_valid(&bad));
    CHECK(!halter_nand_geometry_valid(NULL));

    /* A page built for one size is rejected when read as another. */
    CHECK(load_golden("page_ecg_1lead"));
    halter_page_header_t h;
    const uint8_t *s = NULL;
    size_t len = 0;
    uint32_t other = g_ps == 4096u ? 2048u : 4096u;
    if (other < g_ps) {
        CHECK(halter_page_decode(g_golden, other, &h, &s, &len) != HALTER_OK);
    }
    CHECK_EQ(halter_page_decode(g_golden, 4095, &h, &s, &len), HALTER_ERR_LENGTH);
}

static void test_full_pages(void)
{
    static uint8_t samples[HALTER_NAND_PAGE_SIZE_MAX];
    memset(samples, 0x5A, sizeof(samples));
    const uint32_t body = HALTER_PAGE_BODY_SIZE(g_ps);
    const uint32_t max_frames = body / 3u;
    halter_page_header_t h = ecg1_header();
    h.event_count = 0;
    h.missed_count = 0;
    halter_page_header_t d;
    size_t len = 0;

    h.sample_count = (uint16_t)max_frames;
    CHECK_EQ(halter_page_encode(&h, samples, max_frames * 3u, NULL, g_out, g_ps), HALTER_OK);
    CHECK_EQ(decode(g_out, &d, &len), HALTER_OK);
    CHECK_EQ(len, max_frames * 3u);
    h.sample_count = (uint16_t)(max_frames + 1u);
    CHECK_EQ(halter_page_encode(&h, samples, (max_frames + 1u) * 3u, NULL, g_out, g_ps),
             HALTER_ERR_LENGTH);

    /* Largest frame count that still leaves room for one event. */
    const halter_event_t ev = {0x0201, 0, 1};
    h.event_count = 1;
    uint32_t with_event = (body - HALTER_EVENT_SIZE) / 3u;
    h.sample_count = (uint16_t)with_event;
    CHECK_EQ(halter_page_encode(&h, samples, with_event * 3u, &ev, g_out, g_ps), HALTER_OK);
    CHECK_EQ(decode(g_out, &d, &len), HALTER_OK);
    h.sample_count = (uint16_t)(with_event + 1u);
    CHECK_EQ(halter_page_encode(&h, samples, (with_event + 1u) * 3u, &ev, g_out, g_ps),
             HALTER_ERR_LENGTH);

    /* Event page with the maximum events for this size (255 at 4 KB, 251 at 2 KB). */
    const uint32_t max_ev = halter_page_max_events(g_ps);
    CHECK_EQ(max_ev, g_ps == 4096u ? 255u : 251u);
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
    e.event_count = (uint8_t)max_ev;
    CHECK_EQ(halter_page_encode(&e, NULL, 0, many, g_out, g_ps), HALTER_OK);
    CHECK_EQ(decode(g_out, &d, &len), HALTER_OK);
    CHECK_EQ(d.event_count, max_ev);
    halter_event_t last;
    CHECK_EQ(halter_page_get_event(g_out, g_ps, &d, max_ev - 1u, &last), HALTER_OK);
    CHECK_EQ(last.data, max_ev - 1u);
    if (max_ev < HALTER_PAGE_MAX_EVENTS) {
        e.event_count = (uint8_t)(max_ev + 1u);
        CHECK_EQ(halter_page_encode(&e, NULL, 0, many, g_out, g_ps), HALTER_ERR_LENGTH);
    }
}

typedef struct {
    const char *name;
    uint32_t offset; /* from page start, or from trailer start if from_trailer */
    int from_trailer;
    uint8_t value;
    halter_status_t expected;
} mutation_t;

static void test_rejects_field_mutations(void)
{
    /* Each mutation is resealed so the specific field rule must catch it.
     * Trailer-relative offsets: gap event at trailer-16, lead-off event at trailer-8. */
    const mutation_t m[] = {
        {"magic", 0, 0, 0x00, HALTER_ERR_FORMAT},
        {"version", 2, 0, 2, HALTER_ERR_UNSUPPORTED},
        {"page_type 0", 3, 0, 0, HALTER_ERR_FORMAT},
        {"page_type 3", 3, 0, 3, HALTER_ERR_FORMAT},
        {"lead_mode 0", 4, 0, 0x10, HALTER_ERR_FORMAT},
        {"lead_mode 3", 4, 0, 0x13, HALTER_ERR_FORMAT},
        {"mode reserved bit", 4, 0, 0x15, HALTER_ERR_FORMAT},
        {"encoding 2", 4, 0, 0x21, HALTER_ERR_UNSUPPORTED},
        {"encoding 0", 4, 0, 0x01, HALTER_ERR_UNSUPPORTED},
        {"status bit 7", 5, 0, 0x99, HALTER_ERR_FORMAT},
        {"battery 101", 6, 0, 101, HALTER_ERR_FORMAT},
        {"flash 200", 7, 0, 200, HALTER_ERR_FORMAT},
        {"sample_count 0", 10, 0, 0, HALTER_ERR_FORMAT},
        {"sample_count 4 (event past samples)", 10, 0, 4, HALTER_ERR_FORMAT},
        {"epoch_ms 1018", 21, 0, 0x03, HALTER_ERR_FORMAT},
        {"event_count 3", 22, 0, 3, HALTER_ERR_FORMAT},
        {"event_count 1", 22, 0, 1, HALTER_ERR_FORMAT},
        {"reserved byte 23", 23, 0, 1, HALTER_ERR_FORMAT},
        {"missed_count 4", 30, 0, 4, HALTER_ERR_FORMAT},
        {"fill byte", 100, 0, 0x00, HALTER_ERR_FORMAT},
        {"gap event time_ref past samples", 16 - 2, 1, 5, HALTER_ERR_FORMAT},
        {"gap event data 0", 16 - 4, 1, 0, HALTER_ERR_FORMAT},
        {"event code 0 (low byte)", 8, 1, 0, HALTER_ERR_FORMAT},
    };
    for (size_t i = 0; i < sizeof(m) / sizeof(m[0]); i++) {
        CHECK(load_golden("page_ecg_1lead"));
        uint32_t trailer = HALTER_PAGE_TRAILER_OFFSET(g_ps);
        uint32_t off = m[i].from_trailer ? trailer - m[i].offset : m[i].offset;
        g_golden[off] = m[i].value;
        if (m[i].from_trailer && m[i].offset == 8u) {
            g_golden[off + 1u] = 0; /* code is u16: clear both bytes */
        }
        reseal(g_golden);
        halter_page_header_t h;
        size_t len = 0;
        halter_status_t st = decode(g_golden, &h, &len);
        if (st != m[i].expected) {
            fprintf(stderr, "[%u] mutation '%s': got %d, expected %d\n", (unsigned)g_ps,
                    m[i].name, (int)st, (int)m[i].expected);
        }
        CHECK_EQ(st, m[i].expected);
    }
}

static void test_rejects_integrity_failures(void)
{
    halter_page_header_t h;
    size_t len = 0;
    const uint32_t crc_off = HALTER_PAGE_CRC_OFFSET(g_ps);
    const uint32_t trailer = HALTER_PAGE_TRAILER_OFFSET(g_ps);

    /* Any single bit flip in the CRC-covered area is caught. */
    for (uint32_t off = 0; off < crc_off; off += 97u) {
        CHECK(load_golden("page_ecg_1lead"));
        g_golden[off] ^= 0x01;
        halter_status_t st = decode(g_golden, &h, &len);
        CHECK(st == HALTER_ERR_CRC || st == HALTER_ERR_SIGNATURE);
    }

    CHECK(load_golden("page_ecg_1lead"));
    g_golden[crc_off] ^= 0x80;
    CHECK_EQ(decode(g_golden, &h, &len), HALTER_ERR_CRC);

    CHECK(load_golden("page_ecg_1lead"));
    g_golden[trailer] = 0x00; /* signature */
    reseal(g_golden);
    CHECK_EQ(decode(g_golden, &h, &len), HALTER_ERR_SIGNATURE);

    CHECK(load_golden("page_ecg_1lead"));
    g_golden[trailer + 2u] ^= 0x01; /* sequence echo */
    reseal(g_golden);
    CHECK_EQ(decode(g_golden, &h, &len), HALTER_ERR_SIGNATURE);
}

static void test_erased_truncated_and_args(void)
{
    static uint8_t blank[HALTER_NAND_PAGE_SIZE_MAX];
    memset(blank, 0xFF, sizeof(blank));
    halter_page_header_t h;
    const uint8_t *s = NULL;
    size_t len = 0;
    CHECK_EQ(decode(blank, &h, &len), HALTER_ERR_ERASED);

    blank[g_ps / 2u] = 0xFE; /* torn program: not erased, not valid */
    CHECK_EQ(decode(blank, &h, &len), HALTER_ERR_SIGNATURE);

    CHECK(load_golden("page_ecg_1lead"));
    CHECK_EQ(halter_page_decode(g_golden, g_ps - 1u, &h, &s, &len), HALTER_ERR_LENGTH);
    CHECK_EQ(halter_page_decode(NULL, g_ps, &h, &s, &len), HALTER_ERR_ARG);
    CHECK_EQ(halter_page_decode(g_golden, g_ps, NULL, &s, &len), HALTER_ERR_ARG);

    halter_page_header_t e = ecg1_header();
    uint8_t samples[15] = {0};
    CHECK_EQ(halter_page_encode(&e, samples, 15, k_ecg1_events, g_out, g_ps - 1u),
             HALTER_ERR_LENGTH);
    CHECK_EQ(halter_page_encode(&e, samples, 14, k_ecg1_events, g_out, g_ps), HALTER_ERR_LENGTH);
    CHECK_EQ(halter_page_encode(&e, samples, 15, NULL, g_out, g_ps), HALTER_ERR_ARG);
}

static void test_encode_rejects_invalid_headers(void)
{
    uint8_t samples[15] = {0};

    halter_page_header_t h = ecg1_header();
    h.missed_count = 2; /* gap events total 3 */
    CHECK_EQ(halter_page_encode(&h, samples, 15, k_ecg1_events, g_out, g_ps), HALTER_ERR_FORMAT);

    h = ecg1_header();
    h.first_event_sequence = 1; /* EVENT-only field on an ECG page */
    CHECK_EQ(halter_page_encode(&h, samples, 15, k_ecg1_events, g_out, g_ps), HALTER_ERR_FORMAT);

    halter_page_header_t e;
    memset(&e, 0, sizeof(e));
    e.page_type = HALTER_PAGE_TYPE_EVENT;
    e.accel_x = 1; /* ECG-only field on an EVENT page */
    CHECK_EQ(halter_page_encode(&e, NULL, 0, NULL, g_out, g_ps), HALTER_ERR_FORMAT);

    e.accel_x = 0;
    e.event_count = 1;
    const halter_event_t gap = {HALTER_EVENT_ACQUISITION_GAP, 0, 1};
    CHECK_EQ(halter_page_encode(&e, NULL, 0, &gap, g_out, g_ps), HALTER_ERR_FORMAT);

    h = ecg1_header();
    const halter_event_t zero_gap[2] = {{HALTER_EVENT_ACQUISITION_GAP, 0, 0}, {0x0201, 0, 1}};
    h.missed_count = 0;
    CHECK_EQ(halter_page_encode(&h, samples, 15, zero_gap, g_out, g_ps), HALTER_ERR_FORMAT);
}

int main(void)
{
    static const struct {
        uint32_t page_size;
        const char *suffix;
    } sizes[] = {{4096u, ""}, {2048u, "_2k"}};

    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        g_ps = sizes[i].page_size;
        g_suffix = sizes[i].suffix;
        printf("--- page size %u ---\n", (unsigned)g_ps);
        RUN(test_golden_ecg_1lead_encode);
        RUN(test_golden_ecg_1lead_decode);
        RUN(test_golden_ecg_3lead);
        RUN(test_golden_event_page);
        RUN(test_geometry);
        RUN(test_page_size_validation);
        RUN(test_full_pages);
        RUN(test_rejects_field_mutations);
        RUN(test_rejects_integrity_failures);
        RUN(test_erased_truncated_and_args);
        RUN(test_encode_rejects_invalid_headers);
    }
    return TEST_RESULT();
}

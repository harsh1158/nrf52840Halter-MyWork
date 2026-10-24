/* USB export archive end to end on the simulators: record two sessions through the
 * acquisition pipeline and storage engine (one torn page in session 7), export
 * session 7, and verify the stream. Writes the archive for tools/halter_archive.py. */
#include <stdio.h>
#include <string.h>

#include "test_harness.h"

#include "halter/acq/acquisition.h"
#include "halter/sim/kv_sim.h"
#include "halter/sim/nand_sim.h"
#include "halter/storage/storage.h"
#include "halter/usb/archive.h"
#include "halter/usb/session_source.h"
#include "halter/util/le.h"
#include "halter/util/raw24.h"
#include "halter/util/sha256.h"

#define ADCMAX 0xF30000u
#define PERIOD_NS 3750000u
#define START_MS 1800000000000ull

static halter_nand_sim_t *g_nand;
static halter_kv_sim_t *g_kv;
static halter_storage_t g_st;
static halter_acq_t g_acq;
static halter_session_source_t g_src;
static halter_archive_t g_ar;
static uint8_t g_stream[600000];

static int32_t value_for(uint32_t session, uint32_t n)
{
    return (int32_t)((session * 100000u + n * 37u) % 2000000u) - 1000000;
}

static void write_pending(void)
{
    halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
    if (p != NULL) {
        halter_page_header_t h = p->hdr;
        CHECK_EQ(halter_storage_write(&g_st, &h, p->samples, p->frames * 3u, p->events, false), HALTER_OK);
        halter_acq_page_done(&g_acq);
    }
}

/* Record n samples for a session starting at sample index `first` (a later segment
 * continues the session timeline), skipping reads at `skip_at` (gap of 5). */
static void record(uint32_t session, uint32_t first, uint32_t n, uint32_t skip_at)
{
    halter_acq_config_t c = {.page_size = 4096, .staging_frames = HALTER_ACQ_STAGING_FRAMES, .session_id = session, .period_ns = PERIOD_NS,
                             .adcmax = ADCMAX,
                             .start_epoch_ms = START_MS + session * 1000000u +
                                               (uint64_t)first * PERIOD_NS / 1000000u};
    CHECK_EQ(halter_acq_init(&g_acq, &c), HALTER_OK);
    uint32_t drdy = 0;
    for (uint32_t i = 0; i < n; i++) {
        drdy++;
        if (i >= skip_at && i < skip_at + 5u) {
            continue; /* firmware late: 5 samples missed */
        }
        CHECK_EQ(halter_acq_on_sample(&g_acq, (uint32_t)(value_for(session, first + i) + (int32_t)(ADCMAX / 2u)), drdy),
                 HALTER_OK);
        write_pending();
    }
    CHECK_EQ(halter_acq_flush(&g_acq), HALTER_OK);
    write_pending();
}

static void test_export_session(void)
{
    const halter_nand_geometry_t g = {.page_size = 4096, .spare_size = 256, .pages_per_block = 16,
                                      .block_count = 64, .min_good_blocks = 60};
    g_nand = halter_nand_sim_create(&g, 9);
    g_kv = halter_kv_sim_create();
    CHECK_EQ(halter_storage_init(&g_st, halter_nand_sim_device(g_nand), halter_kv_sim_store(g_kv)), HALTER_OK);
    CHECK_EQ(halter_storage_format(&g_st), HALTER_OK);

    record(7, 0, 6000, 3000);
    /* Torn page inside session 7: next program fails; storage retries on the next page. */
    halter_nand_sim_fail_program(g_nand, g_st.ecg_block * 16u + g_st.ecg_index);
    record(7, 6000, 3000, 100000); /* next segment: starts at sample 6000 (22.5 s, whole ms) */
    /* Session 7 event in the ring. */
    halter_page_header_t eh = {0};
    halter_event_t ev[2] = {{0x0101, 0, 1}, {0x0104, 30, 3}};
    eh.page_type = HALTER_PAGE_TYPE_EVENT;
    eh.battery_percent = 255;
    eh.flash_good_percent = 255;
    eh.session_id = 7;
    eh.epoch_seconds = 1800000000u;
    eh.event_count = 2;
    CHECK_EQ(halter_storage_write(&g_st, &eh, NULL, 0, ev, false), HALTER_OK);
    record(8, 0, 2000, 100000); /* another session afterwards */

    halter_archive_source_t src;
    CHECK_EQ(halter_session_source_init(&g_src, &g_st, 7, &src), HALTER_OK);
    halter_archive_meta_t meta = {.device_uid = 0x1122334455667788ull, .session_id = 7,
                                  .export_utc = 1800001000u, .channel_order = {1, 0xFF, 0xFF},
                                  .sample_period_us = 3750};
    memset(meta.archive_id, 0xA7, 16);
    CHECK_EQ(halter_archive_prepare(&g_ar, &src, &meta), HALTER_OK);
    printf("  archive: %u pages, %u samples, %u missed, %u invalid, %llu bytes\n", g_ar.page_count,
           g_ar.sample_frames, g_ar.missed, g_ar.invalid_pages, (unsigned long long)g_ar.total_length);
    CHECK_EQ(g_ar.sample_frames + g_ar.missed, 9000u - 0u); /* every sample accounted for */
    CHECK_EQ(g_ar.missed, 5);
    CHECK_EQ(g_ar.invalid_pages, 1);
    CHECK(g_ar.total_length < sizeof(g_stream));

    /* Chunked forward read reproduces the stream that prepare hashed. */
    uint64_t off = 0;
    while (off < g_ar.total_length) {
        size_t got = 0;
        CHECK_EQ(halter_archive_read(&g_ar, off, g_stream + off, 4096, &got), HALTER_OK);
        CHECK(got > 0);
        off += got;
    }
    CHECK_EQ(off, g_ar.total_length);
    halter_sha256_t sh;
    uint8_t d[32];
    halter_sha256_init(&sh);
    halter_sha256_update(&sh, g_stream, (size_t)off);
    halter_sha256_final(&sh, d);
    CHECK(memcmp(d, g_ar.sha256, 32) == 0);

    /* Resume: re-read an earlier chunk (backward) and a later one; bytes identical. */
    static uint8_t chunk[4096];
    size_t got = 0;
    CHECK_EQ(halter_archive_read(&g_ar, 4096, chunk, 4096, &got), HALTER_OK);
    CHECK(got == 4096 && memcmp(chunk, g_stream + 4096, 4096) == 0);
    CHECK_EQ(halter_archive_read(&g_ar, 3u * 4096u + 17u, chunk, 1000, &got), HALTER_OK);
    CHECK(got == 1000 && memcmp(chunk, g_stream + 3u * 4096u + 17u, 1000) == 0);

    /* Verify samples in the page records against the generated values. */
    uint32_t pos = 64 + 16 + 40 + 16, end = pos + g_ar.sec[1].data_length, mismatches = 0, n = 0;
    while (pos < end) {
        const uint8_t *r = g_stream + pos;
        uint32_t sess = halter_get_le32(r + 12), count = halter_get_le16(r + 22), nev = r[10];
        uint64_t ms = (uint64_t)halter_get_le32(r + 16) * 1000u + halter_get_le16(r + 20);
        uint64_t page_pos = ((ms - (START_MS + 7000000u)) * 1000000u + PERIOD_NS - 1u) / PERIOD_NS;
        CHECK_EQ(sess, 7);
        uint32_t m = 0;
        for (uint32_t k = 0; k < count; k++) {
            for (uint32_t e = 0; e < nev; e++) {
                const uint8_t *ep = r + 36 + count * 3u + 8u * e;
                if (halter_get_le16(ep) == 0x0204 && halter_get_le16(ep + 2) == k) {
                    m += halter_get_le32(ep + 4);
                }
            }
            uint32_t idx = (uint32_t)(page_pos + k + m);
            /* Sample index recovered from the page timestamp and gap events alone. */
            if (halter_raw24_decode(r + 36 + 3u * k) != value_for(7, idx)) {
                mismatches++;
            }
            n++;
        }
        pos += 36u + count * 3u + nev * 8u;
    }
    CHECK_EQ(n, g_ar.sample_frames);
    CHECK_EQ(mismatches, 0);

    FILE *f = fopen(HALTER_TEST_OUT_DIR "/archive_session7.bin", "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fwrite(g_stream, 1, (size_t)off, f);
        fclose(f);
    }
    f = fopen(HALTER_TEST_OUT_DIR "/archive_session7.sha", "w");
    if (f != NULL) {
        for (int i = 0; i < 32; i++) {
            fprintf(f, "%02x", g_ar.sha256[i]);
        }
        fclose(f);
    }
    CHECK_EQ(halter_nand_sim_stats(g_nand).violations, 0);
    halter_kv_sim_destroy(g_kv);
    halter_nand_sim_destroy(g_nand);
}

int main(void)
{
    RUN(test_export_session);
    return TEST_RESULT();
}

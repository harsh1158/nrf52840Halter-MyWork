/* WBS 5.2 (host): acquisition pipeline rules and end-to-end
 * ADS1293 sim -> driver -> acquisition -> storage engine -> recovery -> read back. */
#include <stdio.h>
#include <string.h>

#include "test_harness.h"

#include "halter/acq/acquisition.h"
#include "halter/afe/ads1293.h"
#include "halter/sim/ads1293_sim.h"
#include "halter/sim/kv_sim.h"
#include "halter/sim/nand_sim.h"
#include "halter/storage/storage.h"
#include "halter/util/raw24.h"

#define PERIOD_NS 3750000u
#define ADCMAX 0xF30000u
#define HALF (ADCMAX / 2u)
#define START_MS 1792800000000ull /* any valid UTC ms */

static halter_acq_t g_acq;

static void acq_setup(uint64_t start_ms)
{
    halter_acq_config_t c = {.page_size = 4096, .staging_frames = HALTER_ACQ_STAGING_FRAMES, .session_id = 7, .period_ns = PERIOD_NS,
                             .adcmax = ADCMAX, .start_epoch_ms = start_ms};
    CHECK_EQ(halter_acq_init(&g_acq, &c), HALTER_OK);
}

/* Feed n in-range samples with consecutive DRDY counts starting after `drdy`. */
static uint32_t feed(uint32_t drdy, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        drdy++;
        CHECK_EQ(halter_acq_on_sample(&g_acq, HALF + drdy, drdy), HALTER_OK);
    }
    return drdy;
}

static void test_contiguous_pages(void)
{
    acq_setup(START_MS);
    uint32_t d = feed(0, 1351);
    CHECK(halter_acq_pending_page(&g_acq) == NULL);
    d = feed(d, 1);
    halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    CHECK_EQ(p->hdr.sample_count, 1352);
    CHECK_EQ(p->hdr.missed_count, 0);
    CHECK_EQ(p->hdr.event_count, 0);
    CHECK_EQ((uint64_t)p->hdr.epoch_seconds * 1000u + p->hdr.epoch_ms, START_MS);
    CHECK_EQ((uint32_t)halter_raw24_decode(&p->samples[0]), 1); /* code HALF+1 */
    halter_acq_page_done(&g_acq);
    d = feed(d, 1352);
    p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    /* Second page starts at sample 1352: 1352 x 3.75 ms = 5070 ms later. */
    CHECK_EQ((uint64_t)p->hdr.epoch_seconds * 1000u + p->hdr.epoch_ms, START_MS + 5070u);
}

static void test_gap_event_and_missed_count(void)
{
    acq_setup(START_MS);
    uint32_t d = feed(0, 10);
    d += 3; /* three DRDY pulses never read */
    d++;
    CHECK_EQ(halter_acq_on_sample(&g_acq, HALF, d), HALTER_OK);
    feed(d, 1341);
    halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    CHECK_EQ(p->hdr.event_count, 1);
    CHECK(p->events[0].code == HALTER_EVENT_ACQUISITION_GAP && p->events[0].time_ref == 10 &&
          p->events[0].data == 3);
    CHECK_EQ(p->hdr.missed_count, 3);
    CHECK_EQ(p->hdr.status & 0x40u, 0);
    /* The page still encodes and decodes (gap sum rule holds). */
    static uint8_t out[4096];
    halter_page_header_t h = p->hdr;
    CHECK_EQ(halter_page_encode(&h, p->samples, p->frames * 3u, p->events, out, 4096), HALTER_OK);
    CHECK_EQ(g_acq.total_missed, 3);
}

static void test_gap_before_first_frame(void)
{
    acq_setup(START_MS);
    CHECK_EQ(halter_acq_on_sample(&g_acq, HALF, 5), HALTER_OK); /* 4 missed before */
    feed(5, 1352);
    halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    CHECK(p->hdr.status & 0x40u);
    CHECK_EQ(p->events[0].time_ref, 0);
    CHECK_EQ(p->events[0].data, 4);
    /* Epoch is the position before the gap: frame 0 is at epoch + 4 periods. */
    CHECK_EQ((uint64_t)p->hdr.epoch_seconds * 1000u + p->hdr.epoch_ms, START_MS);
}

static void test_out_of_range_not_stored(void)
{
    acq_setup(START_MS);
    uint32_t d = feed(0, 5);
    d++;
    CHECK_EQ(halter_acq_on_sample(&g_acq, ADCMAX + 1u, d), HALTER_OK);
    /* Two events (16 B) leave room for 1346 frames: 5 before + 1341 after. */
    feed(d, 1341);
    halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    CHECK_EQ(p->hdr.event_count, 2);
    CHECK(p->events[0].code == HALTER_EVENT_SAMPLE_OUT_OF_RANGE && p->events[0].data == ADCMAX + 1u);
    CHECK(p->events[1].code == HALTER_EVENT_ACQUISITION_GAP && p->events[1].data == 1);
    CHECK_EQ(p->hdr.missed_count, 1);
    CHECK_EQ((uint32_t)halter_raw24_decode(&p->samples[5 * 3]), 7); /* next real sample */
    CHECK_EQ(g_acq.total_out_of_range, 1);
}

static void test_staging_limit(void)
{
    acq_setup(START_MS);
    uint32_t d = feed(0, 1352);
    CHECK(halter_acq_pending_page(&g_acq) != NULL); /* storage has not taken it */
    d = feed(d, HALTER_ACQ_STAGING_FRAMES);
    CHECK_EQ(halter_acq_on_sample(&g_acq, HALF, d + 1u), HALTER_ERR_FULL);
    halter_acq_page_done(&g_acq);
    CHECK_EQ(halter_acq_on_sample(&g_acq, HALF, d + 1u), HALTER_OK);
}

static void test_staging_from_profile(void)
{
    halter_acq_config_t c = {.page_size = 4096, .staging_frames = 3, .session_id = 7,
                             .period_ns = PERIOD_NS, .adcmax = ADCMAX, .start_epoch_ms = START_MS};
    CHECK_EQ(halter_acq_init(&g_acq, &c), HALTER_OK);
    uint32_t d = feed(0, 1352 + 3);
    CHECK_EQ(halter_acq_on_sample(&g_acq, HALF, d + 1u), HALTER_ERR_FULL);
    c.staging_frames = 0;
    CHECK_EQ(halter_acq_init(&g_acq, &c), HALTER_ERR_ARG);
    c.staging_frames = 1352; /* a whole page: storage could never keep up */
    CHECK_EQ(halter_acq_init(&g_acq, &c), HALTER_ERR_ARG);
}

static void test_missed_count_saturates(void)
{
    /* A gap larger than u16: page missed_count saturates, the event keeps the exact count. */
    acq_setup(START_MS);
    uint32_t d = feed(0, 1);
    d += 70000u;
    d = feed(d, 1);
    CHECK_EQ(halter_acq_flush(&g_acq), HALTER_OK);
    halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    CHECK_EQ(p->hdr.missed_count, 0xFFFFu);
    CHECK_EQ(p->hdr.event_count, 1);
    CHECK_EQ(p->events[0].code, HALTER_EVENT_ACQUISITION_GAP);
    CHECK_EQ(p->events[0].data, 70000u);
    CHECK_EQ(g_acq.total_missed, 70000u);
}

static void test_event_placement(void)
{
    /* No room for an event plus another frame: the page closes first and the event
     * starts the next page. */
    acq_setup(START_MS);
    uint32_t d = feed(0, 1350);
    CHECK_EQ(halter_acq_add_event(&g_acq, 0x0201, 0x02), HALTER_OK);
    halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    CHECK_EQ(p->hdr.sample_count, 1350);
    CHECK_EQ(p->hdr.event_count, 0);
    halter_acq_page_done(&g_acq);
    d = feed(d, 1);
    CHECK_EQ(halter_acq_flush(&g_acq), HALTER_OK);
    p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    CHECK(p->hdr.event_count == 1 && p->events[0].time_ref == 0 && p->hdr.sample_count == 1);
    halter_acq_page_done(&g_acq);

    /* Event after the last frame at flush: carried to the next page (time_ref < sample_count). */
    d = feed(d, 10);
    CHECK_EQ(halter_acq_add_event(&g_acq, 0x0202, 0x02), HALTER_OK);
    CHECK_EQ(halter_acq_flush(&g_acq), HALTER_OK);
    p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    CHECK(p->hdr.sample_count == 10 && p->hdr.event_count == 0);
    halter_acq_page_done(&g_acq);
    feed(d, 1);
    CHECK_EQ(halter_acq_flush(&g_acq), HALTER_OK);
    p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    CHECK(p->hdr.event_count == 1 && p->events[0].code == 0x0202 && p->events[0].time_ref == 0);

    CHECK_EQ(halter_acq_add_event(&g_acq, HALTER_EVENT_ACQUISITION_GAP, 1), HALTER_ERR_ARG);
}

static void test_flush_and_invalid_rtc(void)
{
    acq_setup(0);
    feed(0, 100);
    CHECK_EQ(halter_acq_flush(&g_acq), HALTER_OK);
    halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
    CHECK(p != NULL);
    CHECK_EQ(p->hdr.sample_count, 100);
    CHECK(p->hdr.epoch_seconds == 0 && p->hdr.epoch_ms == 0);
}

/* ---- end to end ---- */

static int ms_of(const halter_page_header_t *h, uint64_t *ms)
{
    *ms = (uint64_t)h->epoch_seconds * 1000u + h->epoch_ms;
    return 1;
}

static void test_end_to_end(void)
{
    const halter_nand_geometry_t g = {.page_size = 4096, .spare_size = 256,
                                      .pages_per_block = 64, .block_count = 64,
                                      .min_good_blocks = 60};
    halter_nand_sim_t *nand = halter_nand_sim_create(&g, 3);
    halter_kv_sim_t *kv = halter_kv_sim_create();
    halter_ads1293_sim_t *afe = halter_ads1293_sim_create();
    static halter_storage_t st;
    halter_afe_bus_t bus = halter_ads1293_sim_bus(afe);

    CHECK_EQ(halter_storage_init(&st, halter_nand_sim_device(nand), halter_kv_sim_store(kv)),
             HALTER_OK);
    CHECK_EQ(halter_storage_format(&st), HALTER_OK);
    CHECK_EQ(halter_ads1293_identify(&bus), HALTER_OK);
    halter_ads1293_config_t cfg;
    CHECK_EQ(halter_ads1293_default_config(&cfg), HALTER_OK);
    CHECK_EQ(halter_ads1293_configure_and_start(&bus, &cfg), HALTER_OK);
    acq_setup(START_MS);
    halter_ads1293_sim_advance_ns(afe, 6ull * PERIOD_NS); /* masked startup */

    const uint32_t N = 20000; /* 75 s of signal */
    uint32_t pages = 0, lead_events = 0;
    for (uint32_t n = 0; n < N; n++) {
        halter_ads1293_sim_advance_ns(afe, PERIOD_NS);
        /* Firmware late at a few points: skip reading (samples overwritten -> gaps). */
        if ((n % 3001u) >= 2995u) {
            continue;
        }
        /* One out-of-range conversion. */
        halter_ads1293_sim_force_code(afe, n == 12345u, 0xFFFFFFu);
        uint32_t code = 0;
        CHECK_EQ(halter_ads1293_read_ch1(&bus, &code), HALTER_OK);
        CHECK_EQ(halter_acq_on_sample(&g_acq, code, halter_ads1293_sim_drdy_count(afe)),
                 HALTER_OK);
        if (n % 4000u == 100u) {
            CHECK_EQ(halter_acq_add_event(&g_acq, 0x0201, 0x02), HALTER_OK);
            lead_events++;
        }
        halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
        if (p != NULL) {
            halter_page_header_t h = p->hdr;
            CHECK_EQ(halter_storage_write(&st, &h, p->samples, p->frames * 3u, p->events, false),
                     HALTER_OK);
            halter_acq_page_done(&g_acq);
            pages++;
        }
    }
    CHECK_EQ(halter_acq_flush(&g_acq), HALTER_OK);
    halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
    if (p != NULL) {
        halter_page_header_t h = p->hdr;
        CHECK_EQ(halter_storage_write(&st, &h, p->samples, p->frames * 3u, p->events, false),
                 HALTER_OK);
        halter_acq_page_done(&g_acq);
        pages++;
    }

    /* Reset: recover the storage, then read every ECG page back from the NAND. */
    halter_storage_recovery_t rep;
    CHECK_EQ(halter_storage_init(&st, halter_nand_sim_device(nand), halter_kv_sim_store(kv)),
             HALTER_OK);
    CHECK_EQ(halter_storage_mount(&st, &rep), HALTER_OK);
    CHECK_EQ(rep.pages_invalid, 0);

    static uint8_t buf[4096];
    halter_nand_t dev = halter_nand_sim_device(nand);
    uint64_t expect_pos = 0;
    uint32_t stored = 0, missed = 0, oor = 0, leads = 0, read_pages = 0, mismatches = 0;
    for (uint32_t pg = st.first_ecg * g.pages_per_block; pg < g.block_count * g.pages_per_block;
         pg++) {
        halter_nand_ecc_t ecc;
        halter_page_header_t h;
        const uint8_t *s = NULL;
        size_t len = 0;
        CHECK_EQ(dev.ops->read_page(dev.ctx, pg, buf, &ecc), HALTER_OK);
        if (halter_page_decode(buf, 4096, &h, &s, &len) == HALTER_ERR_ERASED) {
            break;
        }
        CHECK_EQ(halter_page_decode(buf, 4096, &h, &s, &len), HALTER_OK);
        read_pages++;
        /* Page start position recovered from the timestamp alone (3.75 ms steps). */
        uint64_t ms = 0;
        ms_of(&h, &ms);
        uint64_t pos_from_time = ((ms - START_MS) * 1000000u + PERIOD_NS - 1u) / PERIOD_NS;
        CHECK_EQ(pos_from_time, expect_pos);
        uint32_t m = 0;
        for (uint32_t k = 0; k < h.sample_count; k++) {
            for (unsigned e = 0; e < h.event_count; e++) {
                halter_event_t ev;
                (void)halter_page_get_event(buf, 4096, &h, e, &ev);
                if (ev.time_ref == k && ev.code == HALTER_EVENT_ACQUISITION_GAP) {
                    m += ev.data;
                    missed += ev.data;
                }
            }
            uint64_t n = expect_pos + k + m; /* global sample index of frame k */
            int32_t raw = halter_raw24_decode(s + 3u * k);
            if ((uint32_t)(raw + (int32_t)HALF) != halter_ads1293_sim_code_for(afe, (uint32_t)n)) {
                mismatches++;
            }
            stored++;
        }
        for (unsigned e = 0; e < h.event_count; e++) {
            halter_event_t ev;
            (void)halter_page_get_event(buf, 4096, &h, e, &ev);
            oor += ev.code == HALTER_EVENT_SAMPLE_OUT_OF_RANGE;
            leads += ev.code == 0x0201;
        }
        expect_pos += h.sample_count + h.missed_count;
    }
    printf("  e2e: %u pages written, %u read, %u samples stored, %u missed, %u out-of-range, "
           "%u mismatches\n",
           pages, read_pages, stored, missed, oor, mismatches);
    CHECK_EQ(read_pages, pages);
    CHECK_EQ(mismatches, 0);
    CHECK_EQ(stored + missed, N);           /* every sample accounted for */
    CHECK_EQ(missed, 6u * 6u + 1u);         /* 6 skipped reads x 6 windows + 1 out-of-range */
    CHECK_EQ(oor, 1);
    CHECK_EQ(leads, lead_events);
    CHECK_EQ(halter_nand_sim_stats(nand).violations, 0);

    halter_ads1293_sim_destroy(afe);
    halter_kv_sim_destroy(kv);
    halter_nand_sim_destroy(nand);
}

int main(void)
{
    RUN(test_contiguous_pages);
    RUN(test_gap_event_and_missed_count);
    RUN(test_gap_before_first_frame);
    RUN(test_out_of_range_not_stored);
    RUN(test_staging_limit);
    RUN(test_staging_from_profile);
    RUN(test_missed_count_saturates);
    RUN(test_event_placement);
    RUN(test_flush_and_invalid_rtc);
    RUN(test_end_to_end);
    return TEST_RESULT();
}

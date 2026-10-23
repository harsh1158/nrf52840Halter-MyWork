/*
 * WBS 2.3 power-fail campaign. A fixed workload is run once to count every
 * NAND program/erase and every internal-flash write. Then, for each of those
 * operations, the workload is rerun from a fresh device with power cut at
 * exactly that operation, the device is recovered, and the acceptance
 * criteria are checked:
 *   1. zero NAND rule violations (before and after recovery);
 *   2. no invalid page accepted: every page that decodes valid is either an
 *      acknowledged page or the single in-flight page;
 *   3. no acknowledged page lost (loss limited to the in-flight page);
 *   4. no ECG/reserve block erased (V1);
 *   5. sequences continue past the last acknowledged page; writing resumes.
 * The 8-frame acquisition staging part of the loss budget is outside this
 * model (acquisition, WBS 4.2/5.2) and remains pending.
 */
#include <stdio.h>
#include <string.h>

#include "test_harness.h"

#include "halter/sim/kv_sim.h"
#include "halter/sim/nand_sim.h"
#include "halter/storage/storage.h"
#include "storage_fixture.h"

static uint32_t g_runs;
static uint32_t g_inflight_accepted;

/* Workload: idle event traffic that wraps the ring (erase while stopped), then
 * recording with ECG and events, lifecycle checkpoints, then stop.
 * Returns the first status that indicates power loss, or HALTER_OK. */
static halter_status_t workload(void)
{
    const uint32_t ppb = fx.geo.pages_per_block;
    halter_status_t s;
    halter_page_header_t h;
    uint8_t app[HALTER_STORAGE_APP_STATE_SIZE];

    for (uint32_t i = 0; i < HALTER_STORAGE_RING_BLOCKS * ppb + 6u; i++) {
        if ((s = fx_write_event(2, &h)) != HALTER_OK) {
            return s;
        }
    }
    memset(app, 0xA1, sizeof(app));
    if ((s = halter_storage_checkpoint(&fx.st, app)) != HALTER_OK ||
        (s = halter_storage_set_recording(&fx.st, true)) != HALTER_OK) {
        return s;
    }
    for (uint32_t i = 0; i < (HALTER_STORAGE_CHECKPOINT_INTERVAL + 2u) * ppb; i++) {
        if ((s = fx_write_ecg()) != HALTER_OK) {
            return s;
        }
        if (i % 7u == 0u) {
            s = fx_write_event(1, &h);
            if (s != HALTER_OK && s != HALTER_ERR_FULL) { /* ring full while recording is fine */
                return s;
            }
        }
    }
    memset(app, 0xB2, sizeof(app));
    if ((s = halter_storage_checkpoint(&fx.st, app)) != HALTER_OK ||
        (s = halter_storage_set_recording(&fx.st, false)) != HALTER_OK) {
        return s;
    }
    return fx_write_event(3, &h);
}

static int tag_acknowledged(uint32_t tag)
{
    for (uint32_t i = 0; i < fx.ref_count; i++) {
        if (fx.refs[i].tag == tag) {
            return 1;
        }
    }
    return 0;
}

/* Criterion 2: scan the whole device; every valid page is known. */
static int no_unknown_valid_pages(uint32_t inflight_tag)
{
    static uint8_t buf[HALTER_NAND_PAGE_SIZE_MAX];
    halter_nand_t dev = halter_nand_sim_device(fx.nand);
    uint32_t pages = fx.geo.block_count * fx.geo.pages_per_block;
    int ok = 1;
    for (uint32_t p = 0; p < pages; p++) {
        halter_nand_ecc_t ecc;
        halter_page_header_t h;
        const uint8_t *s = NULL;
        size_t len = 0;
        if (dev.ops->read_page(dev.ctx, p, buf, &ecc) != HALTER_OK ||
            ecc == HALTER_NAND_ECC_UNCORRECTABLE ||
            halter_page_decode(buf, fx.geo.page_size, &h, &s, &len) != HALTER_OK) {
            continue;
        }
        if (tag_acknowledged(h.epoch_seconds)) {
            continue;
        }
        if (h.epoch_seconds == inflight_tag) {
            g_inflight_accepted++; /* fully written before the cut: may be recovered */
            continue;
        }
        fprintf(stderr, "page %u: valid but never written (tag %u)\n", (unsigned)p,
                (unsigned)h.epoch_seconds);
        ok = 0;
    }
    return ok;
}

static uint16_t last_ack_sequence(int *have)
{
    static uint8_t buf[HALTER_NAND_PAGE_SIZE_MAX];
    halter_nand_t dev = halter_nand_sim_device(fx.nand);
    *have = fx.ref_count > 0u;
    if (!*have) {
        return 0;
    }
    halter_nand_ecc_t ecc;
    halter_page_header_t h;
    const uint8_t *s = NULL;
    size_t len = 0;
    (void)dev.ops->read_page(dev.ctx, fx.refs[fx.ref_count - 1u].page, buf, &ecc);
    (void)halter_page_decode(buf, fx.geo.page_size, &h, &s, &len);
    return h.page_sequence;
}

static void check_after_cut(const char *what, uint32_t k)
{
    uint32_t inflight = fx.tag - 1u;
    halter_storage_recovery_t rep;
    halter_status_t m = fx_remount(&rep);
    if (m == HALTER_ERR_ERASED) {
        /* Cut before anything durable after format is impossible here: format ran clean. */
        CHECK(0);
        return;
    }
    CHECK_EQ(m, HALTER_OK);
    int ok = 1;
    ok &= fx_violations() == 0u;
    ok &= no_unknown_valid_pages(inflight);
    ok &= fx_verify_all();
    ok &= fx_ecg_blocks_erased_once();

    int have = 0;
    uint16_t last = last_ack_sequence(&have);
    if (have) {
        uint16_t d = (uint16_t)(fx.st.page_sequence - last);
        ok &= d >= 1u && d < 0x8000u;
    }

    /* Writing resumes; a second reset recovers everything again. */
    halter_page_header_t h;
    for (int i = 0; i < 12; i++) {
        halter_status_t s = fx_write_ecg();
        ok &= s == HALTER_OK || s == HALTER_ERR_FULL;
    }
    halter_status_t e = fx_write_event(1, &h);
    ok &= e == HALTER_OK || e == HALTER_ERR_FULL;
    ok &= fx_remount(&rep) == HALTER_OK;
    ok &= fx_verify_all();
    ok &= fx_violations() == 0u;
    if (!ok) {
        fprintf(stderr, "[%u] %s cut at %u failed\n", (unsigned)fx.geo.page_size, what,
                (unsigned)k);
    }
    CHECK(ok);
    g_runs++;
}

static void campaign_nand(uint32_t seed, bool completes)
{
    /* Count NAND program/erase operations in a clean run. */
    fx_setup(seed);
    fx_format();
    halter_sim_stats_t before = halter_nand_sim_stats(fx.nand);
    CHECK_EQ(workload(), HALTER_OK);
    CHECK(fx_verify_all());
    halter_sim_stats_t after = halter_nand_sim_stats(fx.nand);
    uint32_t ops = (uint32_t)((after.programs - before.programs) + (after.erases - before.erases));
    CHECK(after.erases > before.erases); /* workload exercises ring erase */
    fx_teardown();

    for (uint32_t k = 0; k < ops; k++) {
        fx_setup(seed + k);
        fx_format();
        if (completes) {
            halter_nand_sim_power_cut_after_complete(fx.nand, k);
        } else {
            halter_nand_sim_power_cut_after(fx.nand, k);
        }
        halter_status_t s = workload();
        CHECK(s != HALTER_OK); /* the cut must have hit */
        check_after_cut(completes ? "nand(complete)" : "nand(torn)", k);
        fx_teardown();
    }
    printf("  nand ops cut (%s): %u\n", completes ? "completed" : "torn", (unsigned)ops);
}

static void campaign_kv(uint32_t seed, bool applied)
{
    fx_setup(seed);
    fx_format();
    uint32_t before = halter_kv_sim_write_count(fx.kv);
    CHECK_EQ(workload(), HALTER_OK);
    uint32_t writes = halter_kv_sim_write_count(fx.kv) - before;
    fx_teardown();

    for (uint32_t k = 0; k < writes; k++) {
        fx_setup(seed + k);
        fx_format();
        halter_kv_sim_power_cut_after(fx.kv, k, applied);
        halter_status_t s = workload();
        CHECK(s != HALTER_OK);
        check_after_cut(applied ? "kv(applied)" : "kv(lost)", k);
        fx_teardown();
    }
    printf("  kv writes cut (%s): %u\n", applied ? "applied" : "lost", (unsigned)writes);
}

static void test_power_cut_every_nand_operation(void)
{
    campaign_nand(100, false);
    campaign_nand(400, true);
}

static void test_power_cut_every_kv_write(void)
{
    campaign_kv(200, true);
    campaign_kv(300, false);
}

static void test_power_cut_during_recovery(void)
{
    /* Cut the checkpoint write that mount performs, then recover again. */
    fx_setup(7);
    fx_format();
    CHECK_EQ(workload(), HALTER_OK);
    halter_kv_sim_power_cut_after(fx.kv, 0, false);
    halter_storage_recovery_t rep;
    halter_nand_sim_power_on(fx.nand);
    (void)halter_storage_init(&fx.st, halter_nand_sim_device(fx.nand), halter_kv_sim_store(fx.kv));
    CHECK_EQ(halter_storage_mount(&fx.st, &rep), HALTER_ERR_UNCERTAIN);
    check_after_cut("mount", 0);
    fx_teardown();
}

static void test_power_cut_with_program_failure(void)
{
    /* A program failure (page consumed, retried) followed by cuts nearby. */
    for (uint32_t k = 0; k < 12u; k++) {
        fx_setup(500 + k);
        fx_format();
        uint32_t first_ecg_page = fx.st.ecg_block * fx.geo.pages_per_block;
        halter_nand_sim_fail_program(fx.nand, first_ecg_page + 2u);
        /* Event phase has HALTER_STORAGE_RING_BLOCKS * ppb + 6 programs plus ring erases. */
        uint32_t base = HALTER_STORAGE_RING_BLOCKS * fx.geo.pages_per_block + 6u + 1u;
        halter_nand_sim_power_cut_after(fx.nand, base + k);
        (void)workload();
        check_after_cut("pfail+nand", k);
        fx_teardown();
    }
}

int main(void)
{
    for (size_t g = 0; g < FX_GEOMETRY_COUNT; g++) {
        fx_select_geometry(g);
        printf("--- page size %u ---\n", (unsigned)fx.geo.page_size);
        RUN(test_power_cut_every_nand_operation);
        RUN(test_power_cut_every_kv_write);
        RUN(test_power_cut_during_recovery);
        RUN(test_power_cut_with_program_failure);
    }
    printf("recovery runs: %u, in-flight pages found complete and kept: %u\n",
           (unsigned)g_runs, (unsigned)g_inflight_accepted);
    return TEST_RESULT();
}

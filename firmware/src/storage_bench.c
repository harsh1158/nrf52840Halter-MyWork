/*
 * Storage engine bench test on hardware (WBS 4.2). DESTRUCTIVE: formats the whole
 * NAND on first run (owner authorized 2026-10-23). Built only with
 * CONFIG_HALTER_STORAGE_BENCH=y.
 *
 * Phases survive reboots (bench phase kept in internal flash):
 *   A  no format record: format, write PHASE_A_PAGES ECG pages, reboot.
 *   B  recover, verify, write PHASE_B_PAGES more, verify again.
 *   C  every later boot: recover and verify, then write PHASE_C_PAGES pages, slowly
 *      enough that the board can be unplugged mid-write (real power-cut test).
 *
 * The bench waits for a host to open the console before starting, so no result is lost.
 *
 * Verification walks the ECG region in allocation order. Page n carries tag n
 * in epoch_seconds and samples derived from n, so every valid page must hold
 * exactly the next tag; invalid (torn/failed) pages are counted as gaps.
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>

#include "drivers/spi_nand.h"
#include "halter/storage/storage.h"
#include "kv_nvs.h"

LOG_MODULE_REGISTER(storage_bench, LOG_LEVEL_INF);

#define KEY_BENCH_PHASE 0x0100u
#define PHASE_A 0u
#define PHASE_B 1u
#define PHASE_C 2u
#define FRAMES 1352u /* full one-lead page */
#define PHASE_A_PAGES (9u * 64u + 10u) /* crosses one checkpoint interval */
#define PHASE_B_PAGES 200u
#define PHASE_C_PAGES 512u
#define STAGING_BUDGET_US 32000u /* 72 bytes at 2,250 B/s */

static halter_storage_t g_st;
static halter_nand_t g_nand;
static halter_kv_t g_kv;
static uint8_t g_samples[FRAMES * 3u];
static uint8_t g_buf[4096];
static uint32_t g_write_max_us;

static void fill_samples(uint32_t tag)
{
    uint32_t x = tag * 2654435761u + 1u;
    for (uint32_t i = 0; i < sizeof(g_samples); i++) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        g_samples[i] = (uint8_t)x;
    }
}

static halter_status_t write_tag(uint32_t tag)
{
    halter_page_header_t h = {0};
    h.page_type = HALTER_PAGE_TYPE_ECG;
    h.lead_mode = HALTER_LEAD_ONE;
    h.encoding = HALTER_ENCODING_RAW24;
    h.battery_percent = HALTER_PERCENT_UNKNOWN;
    h.flash_good_percent = 100;
    h.sample_count = FRAMES;
    h.session_id = 0xBE5C;
    h.epoch_seconds = tag;
    fill_samples(tag);
    uint32_t t0 = k_cycle_get_32();
    halter_status_t s = halter_storage_write(&g_st, &h, g_samples, sizeof(g_samples), NULL, false);
    uint32_t us = (uint32_t)k_cyc_to_us_floor64(k_cycle_get_32() - t0);
    if (us > g_write_max_us) {
        g_write_max_us = us;
    }
    return s;
}

static bool is_bad(uint32_t b)
{
    return ((g_st.bad[b / 8u] >> (b % 8u)) & 1u) != 0u;
}

/* Walk ECG allocation order to the first erased page. Returns next expected tag. */
static int verify_walk(uint32_t *next_tag, uint32_t *gaps)
{
    const uint32_t ppb = g_nand.geometry.pages_per_block;
    uint32_t expect = 0, invalid = 0, valid = 0, errors = 0;
    for (uint32_t b = g_st.first_ecg; b < g_nand.geometry.block_count; b++) {
        if (is_bad(b) && g_st.runtime_bad_count == 0u) {
            continue; /* factory bad: never written */
        }
        for (uint32_t p = 0; p < ppb; p++) {
            halter_nand_ecc_t ecc;
            if (g_nand.ops->read_page(g_nand.ctx, b * ppb + p, g_buf, &ecc) != HALTER_OK) {
                errors++;
                continue;
            }
            bool erased = true;
            for (uint32_t i = 0; i < sizeof(g_buf) && erased; i++) {
                erased = g_buf[i] == 0xFFu;
            }
            if (erased) {
                goto done;
            }
            halter_page_header_t h;
            const uint8_t *s = NULL;
            size_t len = 0;
            if (ecc == HALTER_NAND_ECC_UNCORRECTABLE ||
                halter_page_decode(g_buf, sizeof(g_buf), &h, &s, &len) != HALTER_OK) {
                invalid++;
                continue;
            }
            fill_samples(h.epoch_seconds);
            if (h.epoch_seconds == expect - 1u && expect != 0u) {
                continue; /* identical retry copy */
            }
            if (h.epoch_seconds != expect || len != sizeof(g_samples) ||
                memcmp(s, g_samples, len) != 0) {
                LOG_ERR("page %u: tag %u, expected %u", b * ppb + p, h.epoch_seconds, expect);
                errors++;
                expect = h.epoch_seconds;
            }
            expect++;
            valid++;
        }
    }
done:
    LOG_INF("verify: %u valid pages, %u invalid (gaps), %u errors", valid, invalid, errors);
    *next_tag = expect;
    *gaps = invalid;
    return errors == 0 ? 0 : -EIO;
}

static int write_many(uint32_t first_tag, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        halter_status_t s = write_tag(first_tag + i);
        if (s != HALTER_OK) {
            LOG_ERR("write tag %u: status %d", first_tag + i, s);
            return -EIO;
        }
    }
    return 0;
}

static int save_phase(uint8_t phase)
{
    return g_kv.ops->write(g_kv.ctx, KEY_BENCH_PHASE, &phase, 1) == HALTER_OK ? 0 : -EIO;
}

int halter_storage_bench(void)
{
    if (halter_spi_nand_init(&g_nand) != 0 || halter_kv_nvs_init(&g_kv) != 0 ||
        halter_storage_init(&g_st, g_nand, g_kv) != HALTER_OK) {
        LOG_ERR("init failed");
        return -EIO;
    }

#ifdef CONFIG_HALTER_STORAGE_BENCH_RESET
    /* One-shot reset build: forget the format so the next bench build reformats. */
    int cr = halter_kv_nvs_clear();
    LOG_WRN("bench reset: internal-flash metadata cleared (rc %d). Flash the bench build next.", cr);
    return cr;
#endif

    uint8_t phase = PHASE_A, fmt[32];
    size_t len = 0;
    (void)g_kv.ops->read(g_kv.ctx, KEY_BENCH_PHASE, &phase, 1, &len);
    bool formatted = g_kv.ops->read(g_kv.ctx, HALTER_KV_KEY_FORMAT, fmt, sizeof(fmt), &len) ==
                     HALTER_OK;
    LOG_INF("bench phase %c, format record %s", 'A' + phase, formatted ? "present" : "absent");

    uint32_t t0 = k_cycle_get_32();
    if (!formatted) {
        LOG_WRN("formatting entire NAND (erases all good blocks)");
        halter_status_t s = halter_storage_format(&g_st);
        LOG_INF("format: status %d, %u ms, runtime-bad %u, first ECG block %u", s,
                (uint32_t)k_cyc_to_ms_floor64(k_cycle_get_32() - t0), g_st.runtime_bad_count,
                g_st.first_ecg);
        if (s != HALTER_OK || save_phase(PHASE_A) != 0) {
            return -EIO;
        }
        phase = PHASE_A;
    } else {
        halter_storage_recovery_t rep;
        halter_status_t s = halter_storage_mount(&g_st, &rep);
        LOG_INF("mount: status %d, %u ms; scanned %u valid %u invalid %u dup %u rebuilt %u", s,
                (uint32_t)k_cyc_to_ms_floor64(k_cycle_get_32() - t0), rep.pages_scanned,
                rep.pages_valid, rep.pages_invalid, rep.pages_duplicate, rep.metadata_rebuilt);
        if (s != HALTER_OK) {
            return -EIO;
        }
    }
    LOG_INF("ring %u-%u, reserve %u/%u, ECG from %u, cursor block %u page %u, next seq %u",
            g_st.ring[0], g_st.ring[3], g_st.reserve[0], g_st.reserve[1], g_st.first_ecg,
            g_st.ecg_block, g_st.ecg_index, g_st.page_sequence);

    uint32_t next = 0, gaps = 0;
    int vr = verify_walk(&next, &gaps);
    int rc = vr;

    if (phase == PHASE_A) {
        rc |= write_many(next, PHASE_A_PAGES);
        rc |= verify_walk(&next, &gaps);
        LOG_INF("phase A: wrote %u pages, max write %u us (staging budget %u us), "
                "checkpoints %u, ECG blocks free %u",
                PHASE_A_PAGES, g_write_max_us, STAGING_BUDGET_US, g_st.stats.checkpoints,
                halter_storage_ecg_blocks_free(&g_st));
        if (rc == 0 && save_phase(PHASE_B) == 0) {
            LOG_INF("phase A: PASS, rebooting for recovery check");
            k_msleep(500);
            sys_reboot(SYS_REBOOT_WARM);
        }
    } else if (phase == PHASE_B) {
        rc |= write_many(next, PHASE_B_PAGES);
        rc |= verify_walk(&next, &gaps);
        LOG_INF("phase B: %s; max write %u us", rc == 0 ? "PASS" : "FAIL", g_write_max_us);
        if (rc == 0) {
            (void)save_phase(PHASE_C);
            LOG_INF("phase C next: unplug the board at any time, then plug it back in");
        }
    } else {
        LOG_INF("phase C: recovery after reset/power cut %s (gaps %u, at most 1 expected per cut)",
                vr == 0 ? "PASS" : "FAIL", gaps);
        uint32_t n = 0;
        for (; n < PHASE_C_PAGES; n++) {
            if (write_tag(next + n) != HALTER_OK) {
                LOG_ERR("write stopped at tag %u", next + n);
                rc = -EIO;
                break;
            }
            if (((n + 1u) % 64u) == 0u) {
                LOG_INF("phase C: %u pages written this boot (last tag %u), max write %u us",
                        n + 1u, next + n, g_write_max_us);
            }
            k_msleep(100); /* about 1 minute for 512 pages: time to unplug mid-write */
        }
        LOG_INF("phase C: done, %u pages this boot, next tag %u; ECG blocks free %u", n, next + n,
                halter_storage_ecg_blocks_free(&g_st));
    }
    return rc;
}

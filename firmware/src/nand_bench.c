/*
 * NAND driver bench test (WBS 4.1). DESTRUCTIVE to BENCH_FIRST_BLOCK..+BENCH_BLOCKS-1 only.
 * Built only with CONFIG_HALTER_NAND_BENCH=y (default n). Owner authorized erasing the
 * pre-existing NAND content on 2026-10-23.
 *
 * Per cycle and block: erase, verify all pages erased, program every page once with a
 * HALTER v1 page, read back, compare bytes, decode, check ECC and that spare byte 0 of
 * page 0 is still 0xFF (bad-block marker untouched). Each page is programmed at most
 * once per erase (tracked here). Ends by erasing the blocks and restoring block lock.
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/spi.h>

#include "drivers/spi_nand.h"
#include "halter/flash/page.h"

LOG_MODULE_REGISTER(nand_bench, LOG_LEVEL_INF);

#define BENCH_FIRST_BLOCK 4080u
#define BENCH_BLOCKS 6u
#define BENCH_CYCLES 3u

static uint8_t g_w[4096];
static uint8_t g_r[4096];
static uint8_t g_samples[4096];
static uint64_t g_programmed[BENCH_BLOCKS]; /* bit per page since last erase */

static uint32_t rng_state = 0x1234567u;
static uint32_t rng(void)
{
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return rng_state = x;
}

static bool buf_ff(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (p[i] != 0xFFu) {
            return false;
        }
    }
    return true;
}

int halter_nand_bench(void)
{
    halter_nand_t dev;
    int rc = halter_spi_nand_init(&dev);
    if (rc != 0) {
        LOG_ERR("driver init failed: %d", rc);
        return rc;
    }
    const uint32_t ppb = dev.geometry.pages_per_block;
    const uint32_t frames = halter_page_max_frames(dev.geometry.page_size, HALTER_LEAD_ONE);
    uint32_t errors = 0, programs = 0, reads = 0, erases = 0, ecc_corr = 0;
    uint16_t seq = 0;

    for (uint32_t b = 0; b < BENCH_BLOCKS; b++) {
        bool bad = true;
        if (dev.ops->is_factory_bad(dev.ctx, BENCH_FIRST_BLOCK + b, &bad) != HALTER_OK || bad) {
            LOG_ERR("block %u is bad or unreadable: bench aborted", BENCH_FIRST_BLOCK + b);
            (void)halter_spi_nand_lock();
            return -EIO;
        }
    }

    for (uint32_t cycle = 0; cycle < BENCH_CYCLES; cycle++) {
        uint32_t t0 = k_cycle_get_32();
        for (uint32_t b = 0; b < BENCH_BLOCKS; b++) {
            uint32_t block = BENCH_FIRST_BLOCK + b;
            halter_status_t s = dev.ops->erase_block(dev.ctx, block);
            erases++;
            if (s != HALTER_OK) {
                LOG_ERR("erase block %u: status %d", block, s);
                errors++;
                continue;
            }
            g_programmed[b] = 0;
            for (uint32_t p = 0; p < ppb; p++) {
                halter_nand_ecc_t ecc;
                s = dev.ops->read_page(dev.ctx, block * ppb + p, g_r, &ecc);
                reads++;
                if (s != HALTER_OK || ecc != HALTER_NAND_ECC_OK || !buf_ff(g_r, sizeof(g_r))) {
                    LOG_ERR("block %u page %u not erased (s %d ecc %d)", block, p, s, ecc);
                    errors++;
                }
            }
            for (uint32_t p = 0; p < ppb; p++) {
                uint32_t page = block * ppb + p;
                if ((g_programmed[b] >> p) & 1u) {
                    LOG_ERR("BUG: page %u would be programmed twice", page);
                    errors++;
                    continue;
                }
                halter_page_header_t h = {0};
                h.page_type = HALTER_PAGE_TYPE_ECG;
                h.lead_mode = HALTER_LEAD_ONE;
                h.encoding = HALTER_ENCODING_RAW24;
                h.battery_percent = 100;
                h.flash_good_percent = 100;
                h.page_sequence = seq++;
                h.sample_count = (uint16_t)frames;
                h.session_id = 0xBE5C0000u | cycle;
                h.epoch_seconds = page;
                for (uint32_t i = 0; i < frames * 3u; i++) {
                    g_samples[i] = (uint8_t)rng();
                }
                if (halter_page_encode(&h, g_samples, frames * 3u, NULL, g_w, 4096) != HALTER_OK) {
                    errors++;
                    continue;
                }
                s = dev.ops->program_page(dev.ctx, page, g_w);
                g_programmed[b] |= (uint64_t)1u << p;
                programs++;
                if (s != HALTER_OK) {
                    LOG_ERR("program page %u: status %d", page, s);
                    errors++;
                    continue;
                }
                halter_nand_ecc_t ecc;
                s = dev.ops->read_page(dev.ctx, page, g_r, &ecc);
                reads++;
                halter_page_header_t d;
                const uint8_t *smp = NULL;
                size_t len = 0;
                if (ecc == HALTER_NAND_ECC_CORRECTED) {
                    ecc_corr++;
                }
                if (s != HALTER_OK || ecc == HALTER_NAND_ECC_UNCORRECTABLE ||
                    memcmp(g_r, g_w, sizeof(g_w)) != 0 ||
                    halter_page_decode(g_r, 4096, &d, &smp, &len) != HALTER_OK ||
                    d.epoch_seconds != page) {
                    LOG_ERR("verify page %u failed (s %d ecc %d)", page, s, ecc);
                    errors++;
                }
            }
            /* Spare byte 0 of page 0 must stay 0xFF, or the block would look factory-bad. */
            bool now_bad = true;
            if (dev.ops->is_factory_bad(dev.ctx, block, &now_bad) != HALTER_OK || now_bad) {
                LOG_ERR("block %u: bad-block marker changed by programming", block);
                errors++;
            }
        }
        uint32_t ms = (uint32_t)k_cyc_to_ms_floor64(k_cycle_get_32() - t0);
        LOG_INF("cycle %u: %u blocks x %u pages, errors so far %u, %u ms", cycle, BENCH_BLOCKS,
                ppb, errors, ms);
    }

    for (uint32_t b = 0; b < BENCH_BLOCKS; b++) {
        if (dev.ops->erase_block(dev.ctx, BENCH_FIRST_BLOCK + b) != HALTER_OK) {
            errors++;
        }
        erases++;
    }
    int lock_rc = halter_spi_nand_lock();
    halter_spi_nand_timing_t t = halter_spi_nand_timing();
    LOG_INF("totals: %u programs, %u reads, %u erases, ECC corrected %u, errors %u", programs,
            reads, erases, ecc_corr, errors);
    LOG_INF("max busy: read %u us, program %u us, erase %u us (datasheet max tPROG 700, tBERS 3000)",
            t.read_max_us, t.program_max_us, t.erase_max_us);
    LOG_INF("block lock restored: %s", lock_rc == 0 ? "yes" : "NO");
    LOG_INF("NAND bench: %s", errors == 0 && lock_rc == 0 ? "PASS" : "FAIL");
    return errors == 0 ? 0 : -EIO;
}

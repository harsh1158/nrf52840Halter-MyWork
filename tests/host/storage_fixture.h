/*
 * Shared fixture for storage tests: NAND + internal-flash simulators, a storage
 * engine instance, and a reference list of every page acknowledged by
 * halter_storage_write(). Each page carries a unique tag in epoch_seconds so it
 * can be identified on the device afterwards.
 */
#ifndef HALTER_STORAGE_FIXTURE_H
#define HALTER_STORAGE_FIXTURE_H

#include <string.h>

#include "halter/sim/kv_sim.h"
#include "halter/sim/nand_sim.h"
#include "halter/storage/storage.h"

#define FX_MAX_REFS 4096u
#define FX_FRAMES 10u
#define FX_GEOMETRY_COUNT 2u

typedef struct {
    uint32_t page;
    uint32_t tag;
    uint8_t type;
    uint32_t erase_gen; /* erase count of the page's block when written */
} fx_ref_t;

static struct {
    halter_nand_geometry_t geo;
    halter_nand_sim_t *nand;
    halter_kv_sim_t *kv;
    halter_storage_t st;
    halter_storage_t st2;
    uint8_t samples[FX_FRAMES * 3u];
    fx_ref_t refs[FX_MAX_REFS];
    uint32_t ref_count;
    uint32_t tag;
} fx;

/* Small blocks (8 pages) make block changes, checkpoints and full conditions frequent. */
static const halter_nand_geometry_t fx_geometries[FX_GEOMETRY_COUNT] = {
    {.page_size = 4096u, .spare_size = 256u, .pages_per_block = 8u, .block_count = 32u,
     .min_good_blocks = 28u},
    {.page_size = 2048u, .spare_size = 64u, .pages_per_block = 8u, .block_count = 32u,
     .min_good_blocks = 28u},
};

static inline void fx_select_geometry(size_t i)
{
    fx.geo = fx_geometries[i];
}

static inline void fx_setup(uint32_t seed)
{
    fx.nand = halter_nand_sim_create(&fx.geo, seed);
    fx.kv = halter_kv_sim_create();
    fx.ref_count = 0;
    fx.tag = 1000;
    (void)halter_storage_init(&fx.st, halter_nand_sim_device(fx.nand),
                              halter_kv_sim_store(fx.kv));
}

static inline void fx_teardown(void)
{
    halter_nand_sim_destroy(fx.nand);
    halter_kv_sim_destroy(fx.kv);
    fx.nand = NULL;
    fx.kv = NULL;
}

static inline void fx_format(void)
{
    halter_status_t s = halter_storage_format(&fx.st);
    CHECK_EQ(s, HALTER_OK);
}

/* Simulated reset: RAM state lost, devices powered again, mount runs recovery. */
static inline halter_status_t fx_remount(halter_storage_recovery_t *rep)
{
    halter_nand_sim_power_on(fx.nand);
    halter_kv_sim_power_on(fx.kv);
    (void)halter_storage_init(&fx.st, halter_nand_sim_device(fx.nand),
                              halter_kv_sim_store(fx.kv));
    return halter_storage_mount(&fx.st, rep);
}

static inline void fx_fill_samples(uint32_t tag)
{
    for (uint32_t i = 0; i < sizeof(fx.samples); i++) {
        fx.samples[i] = (uint8_t)(tag * 31u + i);
    }
}

static inline halter_page_header_t fx_ecg_header(uint32_t tag)
{
    halter_page_header_t h;
    memset(&h, 0, sizeof(h));
    h.page_type = HALTER_PAGE_TYPE_ECG;
    h.lead_mode = HALTER_LEAD_ONE;
    h.encoding = HALTER_ENCODING_RAW24;
    h.battery_percent = 80;
    h.flash_good_percent = 90;
    h.sample_count = FX_FRAMES;
    h.session_id = 1;
    h.epoch_seconds = tag;
    return h;
}

static inline void fx_add_ref(uint8_t type, uint32_t tag)
{
    if (fx.ref_count < FX_MAX_REFS) {
        fx.refs[fx.ref_count].page = fx.st.last_page;
        fx.refs[fx.ref_count].tag = tag;
        fx.refs[fx.ref_count].type = type;
        fx.refs[fx.ref_count].erase_gen =
            halter_nand_sim_erase_count(fx.nand, fx.st.last_page / fx.geo.pages_per_block);
        fx.ref_count++;
    }
}

static inline halter_status_t fx_write_ecg_opt(bool allow_reserve)
{
    uint32_t tag = fx.tag++;
    halter_page_header_t h = fx_ecg_header(tag);
    fx_fill_samples(tag);
    halter_status_t s =
        halter_storage_write(&fx.st, &h, fx.samples, sizeof(fx.samples), NULL, allow_reserve);
    if (s == HALTER_OK) {
        fx_add_ref(HALTER_PAGE_TYPE_ECG, tag);
    }
    return s;
}

static inline halter_status_t fx_write_ecg(void)
{
    return fx_write_ecg_opt(false);
}

static inline halter_status_t fx_write_ecg_reserve(void)
{
    return fx_write_ecg_opt(true);
}

static inline halter_status_t fx_write_event(uint8_t n, halter_page_header_t *out)
{
    uint32_t tag = fx.tag++;
    halter_page_header_t h;
    memset(&h, 0, sizeof(h));
    h.page_type = HALTER_PAGE_TYPE_EVENT;
    h.battery_percent = 80;
    h.flash_good_percent = 90;
    h.epoch_seconds = tag;
    h.event_count = n;
    halter_event_t ev[8];
    for (uint8_t i = 0; i < n && i < 8u; i++) {
        ev[i].code = 0x0801;
        ev[i].time_ref = i;
        ev[i].data = tag;
    }
    halter_status_t s = halter_storage_write(&fx.st, &h, NULL, 0, ev, false);
    if (s == HALTER_OK) {
        fx_add_ref(HALTER_PAGE_TYPE_EVENT, tag);
    }
    if (out != NULL) {
        *out = h;
    }
    return s;
}

/* Every acknowledged page is still on the device, valid, and holds its own data.
 * Only exception: an EVENT page whose ring block was later erased (oldest events
 * dropped by design while stopped). An ECG page has no exception. */
static inline int fx_verify_all(void)
{
    static uint8_t buf[HALTER_NAND_PAGE_SIZE_MAX];
    halter_nand_t dev = halter_nand_sim_device(fx.nand);
    int ok = 1;
    for (uint32_t i = 0; i < fx.ref_count; i++) {
        uint32_t blk = fx.refs[i].page / fx.geo.pages_per_block;
        if (halter_nand_sim_erase_count(fx.nand, blk) != fx.refs[i].erase_gen) {
            if (fx.refs[i].type != HALTER_PAGE_TYPE_EVENT) {
                fprintf(stderr, "ref %u: ECG block %u was erased\n", (unsigned)i, (unsigned)blk);
                ok = 0;
            }
            continue;
        }
        halter_nand_ecc_t ecc;
        halter_page_header_t h;
        const uint8_t *s = NULL;
        size_t len = 0;
        if (dev.ops->read_page(dev.ctx, fx.refs[i].page, buf, &ecc) != HALTER_OK ||
            ecc == HALTER_NAND_ECC_UNCORRECTABLE ||
            halter_page_decode(buf, fx.geo.page_size, &h, &s, &len) != HALTER_OK ||
            h.page_type != fx.refs[i].type || h.epoch_seconds != fx.refs[i].tag) {
            fprintf(stderr, "ref %u (page %u tag %u) not intact\n", (unsigned)i,
                    (unsigned)fx.refs[i].page, (unsigned)fx.refs[i].tag);
            ok = 0;
            continue;
        }
        if (h.page_type == HALTER_PAGE_TYPE_ECG) {
            fx_fill_samples(fx.refs[i].tag);
            if (len != sizeof(fx.samples) || memcmp(s, fx.samples, len) != 0) {
                ok = 0;
            }
        }
    }
    return ok;
}

static inline uint64_t fx_violations(void)
{
    return halter_nand_sim_stats(fx.nand).violations;
}

/* V1: ECG and reserve blocks are erased only by format (exactly once if good). */
static inline int fx_ecg_blocks_erased_once(void)
{
    for (uint32_t b = fx.st.reserve[0]; b < fx.geo.block_count; b++) {
        if (halter_nand_sim_erase_count(fx.nand, b) > 1u) {
            return 0;
        }
    }
    return 1;
}

static inline uint32_t fx_ring_erase_count_max(void)
{
    uint32_t m = 0;
    for (unsigned i = 0; i < HALTER_STORAGE_RING_BLOCKS; i++) {
        uint32_t c = halter_nand_sim_erase_count(fx.nand, fx.st.ring[i]);
        m = c > m ? c : m;
    }
    return m;
}

#endif /* HALTER_STORAGE_FIXTURE_H */

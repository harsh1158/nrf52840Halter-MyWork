#include "halter/sim/nand_sim.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define NONE UINT32_MAX

struct halter_nand_sim {
    halter_nand_geometry_t g;
    uint32_t page_count;
    uint8_t **data;            /* per page; NULL while erased (reads as 0xFF) */
    uint8_t *state;            /* halter_sim_page_state_t per page */
    uint8_t *ecc;              /* halter_nand_ecc_t per page; reset by erase */
    uint8_t *factory_bad;      /* per block */
    uint32_t *erase_count;     /* per block */
    uint32_t *next_index;      /* per block: lowest page index that may still be programmed */
    uint32_t rng;
    uint32_t fail_program_page;
    uint32_t fail_erase_block;
    bool timeout_pending;
    halter_sim_timeout_outcome_t timeout_outcome;
    bool cut_armed;
    bool cut_completes;
    uint32_t cut_countdown;
    bool powered_off;
    halter_sim_timing_t timing;
    halter_sim_stats_t stats;
};

static uint32_t next_rand(halter_nand_sim_t *s)
{
    /* xorshift32: deterministic per seed. */
    uint32_t x = s->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng = x;
    return x;
}

static uint64_t transfer_us(const halter_nand_sim_t *s)
{
    return ((uint64_t)s->g.page_size * 8u * 1000000u) / s->timing.spi_hz;
}

static uint8_t *page_buf(halter_nand_sim_t *s, uint32_t page)
{
    if (s->data[page] == NULL) {
        s->data[page] = malloc(s->g.page_size);
        if (s->data[page] != NULL) {
            memset(s->data[page], 0xFF, s->g.page_size);
        }
    }
    return s->data[page];
}

/* Partial program: bytes before a random cut are written, later bytes only partly
 * (bits can only go 1 -> 0, so unwritten bits stay 1). */
static void write_torn(halter_nand_sim_t *s, uint32_t page, const uint8_t *data)
{
    uint8_t *buf = page_buf(s, page);
    if (buf == NULL) {
        return;
    }
    uint32_t cut = next_rand(s) % s->g.page_size;
    for (uint32_t i = 0; i < s->g.page_size; i++) {
        uint8_t target = i < cut ? data[i] : (uint8_t)(data[i] | (uint8_t)next_rand(s));
        buf[i] &= target;
    }
    s->state[page] = HALTER_SIM_PAGE_TORN;
}

static void write_full(halter_nand_sim_t *s, uint32_t page, const uint8_t *data)
{
    uint8_t *buf = page_buf(s, page);
    if (buf != NULL) {
        memcpy(buf, data, s->g.page_size);
    }
    s->state[page] = HALTER_SIM_PAGE_PROGRAMMED;
}

static void erase_full(halter_nand_sim_t *s, uint32_t block)
{
    uint32_t first = block * s->g.pages_per_block;
    for (uint32_t p = first; p < first + s->g.pages_per_block; p++) {
        free(s->data[p]);
        s->data[p] = NULL;
        s->state[p] = HALTER_SIM_PAGE_ERASED;
        s->ecc[p] = HALTER_NAND_ECC_OK;
    }
    s->erase_count[block]++;
    s->next_index[block] = 0;
}

/* Partial erase: programmed bits randomly return to 1; content unreliable. */
static void erase_torn(halter_nand_sim_t *s, uint32_t block)
{
    uint32_t first = block * s->g.pages_per_block;
    for (uint32_t p = first; p < first + s->g.pages_per_block; p++) {
        if (s->state[p] == HALTER_SIM_PAGE_ERASED) {
            continue;
        }
        uint8_t *buf = page_buf(s, p);
        for (uint32_t i = 0; buf != NULL && i < s->g.page_size; i++) {
            buf[i] |= (uint8_t)next_rand(s);
        }
        s->state[p] = HALTER_SIM_PAGE_TORN;
    }
    s->erase_count[block]++;
}

/* Power-cut and timeout handling shared by program and erase.
 * Returns true if the operation was intercepted; *st is then the result. */
static bool intercept(halter_nand_sim_t *s, bool *torn, bool *complete, halter_status_t *st)
{
    *torn = false;
    *complete = false;
    if (s->cut_armed) {
        if (s->cut_countdown == 0u) {
            s->cut_armed = false;
            s->powered_off = true;
            *torn = !s->cut_completes;
            *complete = s->cut_completes;
            *st = HALTER_ERR_UNCERTAIN;
            return true;
        }
        s->cut_countdown--;
    }
    if (s->timeout_pending) {
        s->timeout_pending = false;
        *torn = s->timeout_outcome == HALTER_SIM_TIMEOUT_TORN;
        *complete = s->timeout_outcome == HALTER_SIM_TIMEOUT_COMPLETED;
        *st = HALTER_ERR_UNCERTAIN;
        return true;
    }
    return false;
}

static halter_status_t sim_read(void *ctx, uint32_t page, uint8_t *buf, halter_nand_ecc_t *ecc)
{
    halter_nand_sim_t *s = ctx;
    if (s->powered_off) {
        return HALTER_ERR_STATE;
    }
    if (buf == NULL || ecc == NULL || page >= s->page_count) {
        return HALTER_ERR_ARG;
    }
    s->stats.reads++;
    s->stats.elapsed_us += s->timing.read_busy_us + transfer_us(s);
    if (s->data[page] == NULL) {
        memset(buf, 0xFF, s->g.page_size);
    } else {
        memcpy(buf, s->data[page], s->g.page_size);
    }
    *ecc = s->state[page] == HALTER_SIM_PAGE_TORN ? HALTER_NAND_ECC_UNCORRECTABLE
                                                  : (halter_nand_ecc_t)s->ecc[page];
    if (*ecc == HALTER_NAND_ECC_UNCORRECTABLE && s->state[page] != HALTER_SIM_PAGE_TORN) {
        buf[next_rand(s) % s->g.page_size] ^= 0x10; /* returned data is damaged */
    }
    return HALTER_OK;
}

static halter_status_t sim_program(void *ctx, uint32_t page, const uint8_t *data)
{
    halter_nand_sim_t *s = ctx;
    if (s->powered_off) {
        return HALTER_ERR_STATE;
    }
    if (data == NULL || page >= s->page_count) {
        return HALTER_ERR_ARG;
    }
    uint32_t block = page / s->g.pages_per_block;
    uint32_t index = page % s->g.pages_per_block;
    /* Pages within a block must be programmed in ascending order (skipping is allowed).
     * VERIFY against the fitted part's datasheet. */
    if (s->factory_bad[block] || s->state[page] != HALTER_SIM_PAGE_ERASED ||
        index < s->next_index[block]) {
        s->stats.violations++;
        return HALTER_ERR_STATE;
    }
    s->next_index[block] = index + 1u; /* consumed whatever the outcome */
    s->stats.programs++;
    s->stats.elapsed_us += transfer_us(s) + s->timing.program_busy_us;

    bool torn, complete;
    halter_status_t st;
    if (intercept(s, &torn, &complete, &st)) {
        if (torn) {
            write_torn(s, page, data);
        } else if (complete) {
            write_full(s, page, data);
        }
        return st;
    }
    if (s->fail_program_page == page) {
        s->fail_program_page = NONE;
        write_torn(s, page, data);
        return HALTER_ERR_IO;
    }
    write_full(s, page, data);
    return HALTER_OK;
}

static halter_status_t sim_erase(void *ctx, uint32_t block)
{
    halter_nand_sim_t *s = ctx;
    if (s->powered_off) {
        return HALTER_ERR_STATE;
    }
    if (block >= s->g.block_count) {
        return HALTER_ERR_ARG;
    }
    if (s->factory_bad[block]) {
        s->stats.violations++;
        return HALTER_ERR_STATE;
    }
    s->stats.erases++;
    s->stats.elapsed_us += s->timing.erase_busy_us;

    bool torn, complete;
    halter_status_t st;
    if (intercept(s, &torn, &complete, &st)) {
        if (torn) {
            erase_torn(s, block);
        } else if (complete) {
            erase_full(s, block);
        }
        return st;
    }
    if (s->fail_erase_block == block) {
        s->fail_erase_block = NONE;
        erase_torn(s, block);
        return HALTER_ERR_IO;
    }
    erase_full(s, block);
    return HALTER_OK;
}

static halter_status_t sim_is_factory_bad(void *ctx, uint32_t block, bool *bad)
{
    halter_nand_sim_t *s = ctx;
    if (s->powered_off) {
        return HALTER_ERR_STATE;
    }
    if (bad == NULL || block >= s->g.block_count) {
        return HALTER_ERR_ARG;
    }
    *bad = s->factory_bad[block] != 0u;
    return HALTER_OK;
}

static const halter_nand_ops_t k_sim_ops = {
    .read_page = sim_read,
    .program_page = sim_program,
    .erase_block = sim_erase,
    .is_factory_bad = sim_is_factory_bad,
};

halter_nand_sim_t *halter_nand_sim_create(const halter_nand_geometry_t *geometry, uint32_t seed)
{
    if (!halter_nand_geometry_valid(geometry)) {
        return NULL;
    }
    halter_nand_sim_t *s = calloc(1, sizeof(*s));
    if (s == NULL) {
        return NULL;
    }
    s->g = *geometry;
    s->page_count = geometry->block_count * geometry->pages_per_block;
    s->data = calloc(s->page_count, sizeof(*s->data));
    s->state = calloc(s->page_count, 1);
    s->ecc = calloc(s->page_count, 1);
    s->factory_bad = calloc(geometry->block_count, 1);
    s->erase_count = calloc(geometry->block_count, sizeof(*s->erase_count));
    s->next_index = calloc(geometry->block_count, sizeof(*s->next_index));
    if (s->data == NULL || s->state == NULL || s->ecc == NULL || s->factory_bad == NULL ||
        s->erase_count == NULL || s->next_index == NULL) {
        halter_nand_sim_destroy(s);
        return NULL;
    }
    s->rng = seed != 0u ? seed : 0x2545F491u;
    s->fail_program_page = NONE;
    s->fail_erase_block = NONE;
    s->timing.spi_hz = 8000000u;
    s->timing.read_busy_us = 140u;
    s->timing.program_busy_us = 700u;
    s->timing.erase_busy_us = 3000u;
    return s;
}

void halter_nand_sim_destroy(halter_nand_sim_t *sim)
{
    if (sim == NULL) {
        return;
    }
    if (sim->data != NULL) {
        for (uint32_t p = 0; p < sim->page_count; p++) {
            free(sim->data[p]);
        }
    }
    free(sim->data);
    free(sim->state);
    free(sim->ecc);
    free(sim->factory_bad);
    free(sim->erase_count);
    free(sim->next_index);
    free(sim);
}

halter_nand_t halter_nand_sim_device(halter_nand_sim_t *sim)
{
    halter_nand_t dev = {.ops = &k_sim_ops, .ctx = sim, .geometry = sim->g};
    return dev;
}

void halter_nand_sim_set_timing(halter_nand_sim_t *sim, const halter_sim_timing_t *timing)
{
    if (timing != NULL && timing->spi_hz != 0u) {
        sim->timing = *timing;
    }
}

void halter_nand_sim_mark_factory_bad(halter_nand_sim_t *sim, uint32_t block)
{
    if (block < sim->g.block_count) {
        sim->factory_bad[block] = 1;
    }
}

void halter_nand_sim_fail_program(halter_nand_sim_t *sim, uint32_t page)
{
    sim->fail_program_page = page;
}

void halter_nand_sim_fail_erase(halter_nand_sim_t *sim, uint32_t block)
{
    sim->fail_erase_block = block;
}

void halter_nand_sim_set_read_ecc(halter_nand_sim_t *sim, uint32_t page, halter_nand_ecc_t ecc)
{
    if (page < sim->page_count) {
        sim->ecc[page] = (uint8_t)ecc;
    }
}

void halter_nand_sim_timeout_next(halter_nand_sim_t *sim, halter_sim_timeout_outcome_t outcome)
{
    sim->timeout_pending = true;
    sim->timeout_outcome = outcome;
}

void halter_nand_sim_power_cut_after(halter_nand_sim_t *sim, uint32_t n)
{
    sim->cut_armed = true;
    sim->cut_completes = false;
    sim->cut_countdown = n;
}

void halter_nand_sim_power_cut_after_complete(halter_nand_sim_t *sim, uint32_t n)
{
    sim->cut_armed = true;
    sim->cut_completes = true;
    sim->cut_countdown = n;
}

void halter_nand_sim_power_on(halter_nand_sim_t *sim)
{
    /* Device state survives; pending one-shot faults do not. */
    sim->powered_off = false;
    sim->cut_armed = false;
    sim->timeout_pending = false;
    sim->fail_program_page = NONE;
    sim->fail_erase_block = NONE;
}

halter_sim_page_state_t halter_nand_sim_page_state(const halter_nand_sim_t *sim, uint32_t page)
{
    return page < sim->page_count ? (halter_sim_page_state_t)sim->state[page]
                                  : HALTER_SIM_PAGE_ERASED;
}

uint32_t halter_nand_sim_erase_count(const halter_nand_sim_t *sim, uint32_t block)
{
    return block < sim->g.block_count ? sim->erase_count[block] : 0u;
}

halter_sim_stats_t halter_nand_sim_stats(const halter_nand_sim_t *sim)
{
    return sim->stats;
}

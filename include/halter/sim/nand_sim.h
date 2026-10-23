/*
 * Host NAND behaviour model (WBS 2.1). Test-only: never linked into firmware.
 *
 * Models: one program per page, in-order page programming within a block, block erase, factory/runtime bad blocks,
 * program/erase failure, ECC outcomes, timeouts with unknown outcome,
 * power cut during program/erase, and approximate timing. Violations of
 * NAND rules are refused and counted instead of silently corrupting.
 */
#ifndef HALTER_NAND_SIM_H
#define HALTER_NAND_SIM_H

#include <stdint.h>

#include "halter/flash/nand_if.h"

typedef struct halter_nand_sim halter_nand_sim_t;

typedef enum {
    HALTER_SIM_PAGE_ERASED = 0,
    HALTER_SIM_PAGE_PROGRAMMED,
    HALTER_SIM_PAGE_TORN /* interrupted or failed program/erase: content unreliable */
} halter_sim_page_state_t;

typedef enum {
    HALTER_SIM_TIMEOUT_COMPLETED = 0, /* operation finished despite the timeout */
    HALTER_SIM_TIMEOUT_TORN,          /* operation partly done */
    HALTER_SIM_TIMEOUT_NOT_STARTED    /* nothing changed */
} halter_sim_timeout_outcome_t;

typedef struct {
    uint32_t spi_hz;            /* default 8 MHz */
    uint32_t read_busy_us;      /* default 140 */
    uint32_t program_busy_us;   /* default 700 */
    uint32_t erase_busy_us;     /* default 3000 */
} halter_sim_timing_t;

typedef struct {
    uint64_t reads;
    uint64_t programs;
    uint64_t erases;
    uint64_t violations; /* NAND rule violations by the caller; must stay 0 */
    uint64_t elapsed_us; /* simulated device time */
} halter_sim_stats_t;

/* Returns NULL on invalid geometry or allocation failure. seed drives torn-data patterns. */
halter_nand_sim_t *halter_nand_sim_create(const halter_nand_geometry_t *geometry, uint32_t seed);
void halter_nand_sim_destroy(halter_nand_sim_t *sim);

/* Interface view for code under test. */
halter_nand_t halter_nand_sim_device(halter_nand_sim_t *sim);

void halter_nand_sim_set_timing(halter_nand_sim_t *sim, const halter_sim_timing_t *timing);

/* Fault injection. Each one-shot fault applies to the next matching operation. */
void halter_nand_sim_mark_factory_bad(halter_nand_sim_t *sim, uint32_t block);
void halter_nand_sim_fail_program(halter_nand_sim_t *sim, uint32_t page);
void halter_nand_sim_fail_erase(halter_nand_sim_t *sim, uint32_t block);
void halter_nand_sim_set_read_ecc(halter_nand_sim_t *sim, uint32_t page, halter_nand_ecc_t ecc);
void halter_nand_sim_timeout_next(halter_nand_sim_t *sim, halter_sim_timeout_outcome_t outcome);

/*
 * Power cut: the (n+1)th program/erase from now is interrupted (torn) and
 * returns HALTER_ERR_UNCERTAIN; afterwards every operation returns
 * HALTER_ERR_STATE until halter_nand_sim_power_on().
 */
void halter_nand_sim_power_cut_after(halter_nand_sim_t *sim, uint32_t n);
/* As above, but the interrupted operation had already completed (cut before verify). */
void halter_nand_sim_power_cut_after_complete(halter_nand_sim_t *sim, uint32_t n);
void halter_nand_sim_power_on(halter_nand_sim_t *sim);

/* Inspection for tests. */
halter_sim_page_state_t halter_nand_sim_page_state(const halter_nand_sim_t *sim, uint32_t page);
uint32_t halter_nand_sim_erase_count(const halter_nand_sim_t *sim, uint32_t block);
halter_sim_stats_t halter_nand_sim_stats(const halter_nand_sim_t *sim);

#endif /* HALTER_NAND_SIM_H */

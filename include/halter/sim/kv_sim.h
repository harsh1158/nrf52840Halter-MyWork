/* Host model of the internal-flash key-value store. Test-only. */
#ifndef HALTER_KV_SIM_H
#define HALTER_KV_SIM_H

#include <stdbool.h>
#include <stdint.h>

#include "halter/storage/kv_if.h"

typedef struct halter_kv_sim halter_kv_sim_t;

halter_kv_sim_t *halter_kv_sim_create(void);
void halter_kv_sim_destroy(halter_kv_sim_t *sim);
halter_kv_t halter_kv_sim_store(halter_kv_sim_t *sim);

/*
 * Power cut on the (n+1)th write from now: that write is applied if `applied`
 * is true, otherwise dropped; it returns HALTER_ERR_UNCERTAIN and the store
 * then refuses everything with HALTER_ERR_STATE until power_on.
 */
void halter_kv_sim_power_cut_after(halter_kv_sim_t *sim, uint32_t n, bool applied);
void halter_kv_sim_power_on(halter_kv_sim_t *sim);

/* Lose every record (e.g. internal flash replaced or corrupted beyond use). */
void halter_kv_sim_wipe(halter_kv_sim_t *sim);

uint32_t halter_kv_sim_write_count(const halter_kv_sim_t *sim);

#endif /* HALTER_KV_SIM_H */

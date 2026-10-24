/*
 * Register-level ADS1293 model for host tests. Test-only: never linked into firmware.
 *
 * Models: power-on defaults, read-only registers, write lock while converting,
 * auto-increment (stops at 0x4F), R2/R3 "one bit only" rule, crystal clock start,
 * conversions at fS / (R1 R2 R3) on an exact tick timebase, DRDYB masking for the
 * first 6 periods, a hardware DRDY pulse counter (as GPIOTE/PPI would count),
 * overruns when the host does not read in time, latched error registers, a
 * deterministic test signal, and fault injection. Not a model of analog
 * behaviour (noise, electrode contact, filter response).
 */
#ifndef HALTER_ADS1293_SIM_H
#define HALTER_ADS1293_SIM_H

#include <stdbool.h>
#include <stdint.h>

#include "halter/afe/ads1293.h"

typedef struct halter_ads1293_sim halter_ads1293_sim_t;

halter_ads1293_sim_t *halter_ads1293_sim_create(void);
void halter_ads1293_sim_destroy(halter_ads1293_sim_t *sim);
halter_afe_bus_t halter_ads1293_sim_bus(halter_ads1293_sim_t *sim);

/* Advance simulated time; conversions happen as the configuration dictates. */
void halter_ads1293_sim_advance_ns(halter_ads1293_sim_t *sim, uint64_t ns);

/* Hardware DRDY pulses since power-on (what the MCU's PPI counter would show). */
uint32_t halter_ads1293_sim_drdy_count(const halter_ads1293_sim_t *sim);
/* New data not yet read (DRDYB low). */
bool halter_ads1293_sim_data_pending(const halter_ads1293_sim_t *sim);
/* Conversions overwritten before being read. */
uint32_t halter_ads1293_sim_overruns(const halter_ads1293_sim_t *sim);

/* Code the simulator produced for conversion n (0 = first unmasked), for verification. */
uint32_t halter_ads1293_sim_code_for(const halter_ads1293_sim_t *sim, uint32_t n);

/* Fault injection. */
void halter_ads1293_sim_set_lead_off(halter_ads1293_sim_t *sim, uint8_t inputs_mask);
void halter_ads1293_sim_set_out_of_range(halter_ads1293_sim_t *sim, bool on);
void halter_ads1293_sim_force_code(halter_ads1293_sim_t *sim, bool on, uint32_t code);
/* Bus does not reach the device (e.g. open MOSI joint): reads return 0, writes are lost. */
void halter_ads1293_sim_set_no_response(halter_ads1293_sim_t *sim, bool on);

/* Direct register peek for tests (no side effects). */
uint8_t halter_ads1293_sim_peek(const halter_ads1293_sim_t *sim, uint8_t addr);

#endif /* HALTER_ADS1293_SIM_H */

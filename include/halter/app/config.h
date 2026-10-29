/*
 * Device configuration (NAND v0.6 s10a key registry; BLE ICD 4.4/4.5, USB 0x10/0x11).
 * Transport-free: BLE and USB pass the request payload here and map the result.
 *
 * Implemented keys (others are rejected as unknown until they have behavior):
 *   0x0001 lead_mode        u8   service write, stopped only (1; 2 after three-lead validation)
 *   0x0002 sample_period_ns u32  service write, stopped only; must give a valid
 *                                recording profile (exact ADS1293 rate, whole us)
 *   0x0005 afe_adcmax       u32  read-only, derived from the period
 *   0x00F0 config_version   u32  read-only, +1 on every accepted SET
 *
 * GET request:  key_count u16, key u16 x key_count (0 = all keys).
 * GET/SET result: config_version u32, entry_count u16, reserved u16,
 *                 entries (key u16, length u8, value LE).
 * SET request:  expected_config_version u32, entry_count u16, reserved u16, entries.
 * SET is all-or-nothing. The caller persists the new record (internal flash key
 * 0x0004) before sending the result and applies it only after that succeeds.
 */
#ifndef HALTER_CONFIG_H
#define HALTER_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "halter/app/profile.h"

#define HALTER_CFG_KEY_LEAD_MODE 0x0001u
#define HALTER_CFG_KEY_SAMPLE_PERIOD_NS 0x0002u
#define HALTER_CFG_KEY_AFE_ADCMAX 0x0005u
#define HALTER_CFG_KEY_CONFIG_VERSION 0x00F0u

#define HALTER_KV_KEY_CONFIG 0x0004u
#define HALTER_CONFIG_RECORD_SIZE 12u
#define HALTER_CONFIG_RECORD_FORMAT 1u
#define HALTER_CONFIG_MAX_LEAD_MODE 1u /* three lead not validated yet */
#define HALTER_CONFIG_RESULT_MAX 33u   /* GET of all keys: 8 + 4 + 3 x 7 */

typedef struct {
    uint32_t version;
    uint8_t lead_mode;
    uint32_t period_ns;
} halter_config_t;

typedef enum {
    HALTER_CFG_OK = 0,
    HALTER_CFG_BAD_LENGTH,
    HALTER_CFG_INVALID_ARGUMENT, /* unknown, duplicate, read-only or out-of-range key */
    HALTER_CFG_INVALID_STATE,    /* SET while a session is active */
    HALTER_CFG_VERSION_MISMATCH, /* expected_config_version differs: busy/concurrent change */
    HALTER_CFG_STORAGE_FAILED,   /* caller could not persist the record: nothing applied */
} halter_cfg_result_t;

/* Profile input for this configuration; geometry and stall budget come from base. */
void halter_config_profile_in(const halter_config_t *c, const halter_profile_in_t *base,
                              halter_profile_in_t *in);

void halter_config_encode(const halter_config_t *c, uint8_t out[HALTER_CONFIG_RECORD_SIZE]);
/* HALTER_ERR_FORMAT for a wrong length, format or lead mode (the profile is checked separately). */
halter_status_t halter_config_decode(halter_config_t *c, const uint8_t *in, size_t len);

/* GET: `p` is the profile of `c` (for derived keys). out needs HALTER_CONFIG_RESULT_MAX. */
halter_cfg_result_t halter_config_get(const halter_config_t *c, const halter_profile_t *p,
                                      const uint8_t *req, size_t len, uint8_t *out, size_t cap,
                                      size_t *out_len);

/*
 * SET: validate against `cur` and build the new configuration and its profile
 * (version incremented). Nothing is changed in `cur`.
 */
halter_cfg_result_t halter_config_set(const halter_config_t *cur, const halter_profile_in_t *base,
                                      bool session_active, const uint8_t *req, size_t len,
                                      halter_config_t *next, halter_profile_t *next_profile);

#endif /* HALTER_CONFIG_H */

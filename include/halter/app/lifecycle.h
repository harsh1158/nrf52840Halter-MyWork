/*
 * Recording lifecycle state machine (WBS 6.1). Pure logic: no I/O, time and
 * check results are inputs; actions and events are outputs for the caller.
 *
 * Sources: Product Requirements s4, Firmware Architecture s6, decisions
 * A101-A118, A108/A114/A159/A213. Transition table:
 * docs/specs/HALTER_Lifecycle_v0.1_draft.md.
 *
 * Authorization is OPEN (production security design). Callers pass permission
 * bits derived from authenticated claims by the security layer; this module
 * only enforces them.
 */
#ifndef HALTER_LIFECYCLE_H
#define HALTER_LIFECYCLE_H

#include <stdbool.h>
#include <stdint.h>

#include "halter/common/halter_status.h"

typedef enum {
    HALTER_REC_IDLE = 0,    /* no valid prescription */
    HALTER_REC_READY,       /* prescription provisioned, not started */
    HALTER_REC_RECORDING,
    HALTER_REC_PAUSED,      /* manual pause: explicit authorized resume only */
    HALTER_REC_INTERRUPTED, /* automatic stop; see hold reason */
    HALTER_REC_FINALIZED    /* manual stop or expiry: permanent */
} halter_rec_state_t;

/* Why recording is not running (INTERRUPTED), as bit flags. */
#define HALTER_HOLD_RESET 0x01u          /* power interruption / reset */
#define HALTER_HOLD_STORAGE_FULL 0x02u
#define HALTER_HOLD_BATTERY 0x04u        /* critical battery */
#define HALTER_HOLD_RTC_INVALID 0x08u
#define HALTER_HOLD_CRITICAL_FAULT 0x10u /* hardware/data integrity; service only */
#define HALTER_HOLD_RECOVERY 0x20u       /* storage recovery incomplete */

/* Permission bits from authenticated authorization claims (security layer). */
#define HALTER_PERM_START 0x01u
#define HALTER_PERM_PAUSE 0x02u
#define HALTER_PERM_RESUME 0x04u
#define HALTER_PERM_STOP 0x08u
#define HALTER_PERM_SET_TIME 0x10u
#define HALTER_PERM_SERVICE 0x20u /* clear critical fault, authorize reclamation outcome */

/* Results (mapped to BLE result codes by the protocol layer). */
typedef enum {
    HALTER_LC_OK = 0,
    HALTER_LC_NOT_AUTHORIZED,
    HALTER_LC_INVALID_STATE,
    HALTER_LC_PRESCRIPTION_INVALID, /* none, unverified, start-by passed, or expired */
    HALTER_LC_RTC_INVALID,
    HALTER_LC_CHECKS_FAILED,        /* storage/battery/AFE/contact/health */
    HALTER_LC_CRITICAL_FAULT,
    HALTER_LC_STORAGE_FULL
} halter_lc_result_t;

/* Device checks evaluated by the caller just before the decision. */
typedef struct {
    bool rtc_valid;
    bool storage_ready;   /* recovery complete, pre-erased reserve available */
    bool battery_ok;
    bool afe_ok;
    bool contact_ok;      /* lead/contact validation passed */
    bool health_ok;
} halter_lc_checks_t;

/* Prescription as validated by the security layer (signature profile OPEN). */
typedef struct {
    bool verified;
    uint32_t assignment_id;
    uint32_t start_by_epoch;  /* UTC seconds */
    uint32_t duration_s;
} halter_prescription_t;

typedef struct {
    halter_rec_state_t state;
    uint8_t hold;              /* HALTER_HOLD_* when INTERRUPTED */
    halter_prescription_t rx;
    uint32_t session_id;       /* 0 until first start */
    uint16_t segment;          /* 0-based within session */
    uint32_t start_epoch;      /* accepted start (UTC s) */
    uint32_t expiry_epoch;     /* start + duration; never extended by time correction */
    bool time_restored;        /* authorized time restoration since RTC fault */
    bool reclamation_done;     /* verified authorized reclamation since storage full */
} halter_lifecycle_t;

/* What the caller must do after a decision. */
#define HALTER_LC_ACT_START_ACQ 0x01u  /* start acquisition (new segment) */
#define HALTER_LC_ACT_STOP_ACQ 0x02u   /* stop acquisition, flush pages */
#define HALTER_LC_ACT_PERSIST 0x04u    /* write checkpoint (state change) */

#define HALTER_LC_MAX_EVENTS 3u

typedef struct {
    uint8_t actions;
    uint8_t event_count;
    uint16_t event_code[HALTER_LC_MAX_EVENTS];
    uint32_t event_data[HALTER_LC_MAX_EVENTS];
} halter_lc_output_t;

void halter_lc_init(halter_lifecycle_t *lc);

/* Provision a verified prescription (service). Only from IDLE/READY/FINALIZED. */
halter_lc_result_t halter_lc_provision(halter_lifecycle_t *lc, uint8_t perms,
                                       const halter_prescription_t *rx, halter_lc_output_t *out);

halter_lc_result_t halter_lc_start(halter_lifecycle_t *lc, uint8_t perms, uint16_t reason,
                                   uint32_t now, const halter_lc_checks_t *chk,
                                   uint32_t new_session_id, halter_lc_output_t *out);
halter_lc_result_t halter_lc_pause(halter_lifecycle_t *lc, uint8_t perms, uint16_t reason,
                                   halter_lc_output_t *out);
halter_lc_result_t halter_lc_resume(halter_lifecycle_t *lc, uint8_t perms, uint16_t reason,
                                    uint32_t now, const halter_lc_checks_t *chk,
                                    halter_lc_output_t *out);
halter_lc_result_t halter_lc_stop(halter_lifecycle_t *lc, uint8_t perms, uint16_t reason,
                                  halter_lc_output_t *out);

/* Periodic: expiry and RTC validity. */
void halter_lc_tick(halter_lifecycle_t *lc, uint32_t now, bool rtc_valid, halter_lc_output_t *out);

/* Automatic stop conditions (HALTER_HOLD_STORAGE_FULL / BATTERY / CRITICAL_FAULT). */
void halter_lc_condition(halter_lifecycle_t *lc, uint8_t hold, halter_lc_output_t *out);

/* Condition cleared: battery recovered/charged, or verified authorized reclamation.
 * May auto-resume the same valid assignment if every check passes. */
void halter_lc_condition_cleared(halter_lifecycle_t *lc, uint8_t hold, uint32_t now,
                                 const halter_lc_checks_t *chk, halter_lc_output_t *out);

/* Authorized time restoration after an RTC fault. Does not resume. */
halter_lc_result_t halter_lc_time_restored(halter_lifecycle_t *lc, uint8_t perms, uint32_t now,
                                           halter_lc_output_t *out);

/* Service clears a critical fault (does not resume). */
halter_lc_result_t halter_lc_clear_fault(halter_lifecycle_t *lc, uint8_t perms,
                                         halter_lc_output_t *out);

/* After reset: restored state, whether storage recovery completed, and checks.
 * Decides automatic resume per the cause-dependent rules. */
void halter_lc_on_boot(halter_lifecycle_t *lc, bool recovery_ok, uint32_t now,
                       const halter_lc_checks_t *chk, halter_lc_output_t *out);

/* BLE link changes never change recording state (requirement); provided so callers
 * and tests can route them through the state machine explicitly. */
void halter_lc_ble_link(halter_lifecycle_t *lc, bool connected, halter_lc_output_t *out);

/* 16-byte form stored in the storage checkpoint (opaque app state). */
#define HALTER_LC_STATE_SIZE 16u
void halter_lc_serialize(const halter_lifecycle_t *lc, uint8_t out[HALTER_LC_STATE_SIZE]);
halter_status_t halter_lc_deserialize(halter_lifecycle_t *lc, const uint8_t in[HALTER_LC_STATE_SIZE]);

#endif /* HALTER_LIFECYCLE_H */

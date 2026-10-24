#include "halter/app/lifecycle.h"

#include <string.h>

#include "halter/util/le.h"

/* Event codes (NAND v0.6 section 10b). */
#define EV_REC_STARTED 0x0101u
#define EV_REC_PAUSED 0x0102u
#define EV_REC_RESUMED 0x0103u
#define EV_REC_STOPPED 0x0104u
#define EV_PRESCRIPTION_EXPIRED 0x0105u
#define EV_AUTO_RESUMED 0x0106u
#define EV_AUTO_RESUME_BLOCKED 0x0107u
#define EV_SEGMENT_CLOSED 0x0108u
#define EV_STORAGE_FULL_STOP 0x0303u
#define EV_BATTERY_CRITICAL 0x0402u
#define EV_RTC_INVALID 0x0501u
#define EV_TIME_CORRECTED 0x0502u

/* Hold-byte bits beyond HALTER_HOLD_* (persisted with the state). */
#define HOLD_FLAG_TIME_RESTORED 0x40u
#define HOLD_FLAG_RECLAIMED 0x80u
#define HOLD_MASK 0x3Fu

static void out_reset(halter_lc_output_t *out)
{
    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
}

static void emit(halter_lc_output_t *out, uint16_t code, uint32_t data)
{
    if (out != NULL && out->event_count < HALTER_LC_MAX_EVENTS) {
        out->event_code[out->event_count] = code;
        out->event_data[out->event_count] = data;
        out->event_count++;
    }
}

static void act(halter_lc_output_t *out, uint8_t a)
{
    if (out != NULL) {
        out->actions |= a;
    }
}

static bool checks_pass(const halter_lc_checks_t *c)
{
    return c != NULL && c->rtc_valid && c->storage_ready && c->battery_ok && c->afe_ok &&
           c->contact_ok && c->health_ok;
}

static bool active_session(const halter_lifecycle_t *lc)
{
    return lc->state == HALTER_REC_RECORDING || lc->state == HALTER_REC_PAUSED ||
           lc->state == HALTER_REC_INTERRUPTED;
}

static void finalize(halter_lifecycle_t *lc, halter_lc_output_t *out, uint16_t ev, uint32_t data)
{
    if (lc->state == HALTER_REC_RECORDING) {
        act(out, HALTER_LC_ACT_STOP_ACQ);
        emit(out, EV_SEGMENT_CLOSED, lc->segment);
    }
    lc->state = HALTER_REC_FINALIZED;
    lc->hold = 0;
    lc->rx.verified = false; /* a new start needs a new prescription */
    emit(out, ev, data);
    act(out, HALTER_LC_ACT_PERSIST);
}

static void interrupt(halter_lifecycle_t *lc, uint8_t hold, halter_lc_output_t *out)
{
    if (lc->state == HALTER_REC_RECORDING) {
        act(out, HALTER_LC_ACT_STOP_ACQ);
        emit(out, EV_SEGMENT_CLOSED, lc->segment);
        lc->state = HALTER_REC_INTERRUPTED;
        lc->hold = 0;
    }
    if (lc->state == HALTER_REC_INTERRUPTED || lc->state == HALTER_REC_PAUSED) {
        if (hold & HALTER_HOLD_RTC_INVALID) {
            lc->time_restored = false;
        }
        if (hold & HALTER_HOLD_STORAGE_FULL) {
            lc->reclamation_done = false;
        }
        /* A paused session keeps PAUSED; the hold still blocks its resume. */
        lc->hold |= hold;
        act(out, HALTER_LC_ACT_PERSIST);
    }
}

/* Start a new segment of the current session. */
static void run_segment(halter_lifecycle_t *lc, halter_lc_output_t *out, bool first)
{
    if (!first) {
        lc->segment++;
    }
    lc->state = HALTER_REC_RECORDING;
    lc->hold = 0;
    lc->time_restored = false;
    lc->reclamation_done = false;
    act(out, HALTER_LC_ACT_START_ACQ | HALTER_LC_ACT_PERSIST);
}

void halter_lc_init(halter_lifecycle_t *lc)
{
    memset(lc, 0, sizeof(*lc));
}

halter_lc_result_t halter_lc_provision(halter_lifecycle_t *lc, uint8_t perms,
                                       const halter_prescription_t *rx, halter_lc_output_t *out)
{
    out_reset(out);
    if (!(perms & HALTER_PERM_SERVICE)) {
        return HALTER_LC_NOT_AUTHORIZED;
    }
    if (active_session(lc)) {
        return HALTER_LC_INVALID_STATE;
    }
    if (rx == NULL || !rx->verified || rx->duration_s == 0u) {
        return HALTER_LC_PRESCRIPTION_INVALID;
    }
    lc->rx = *rx;
    lc->state = HALTER_REC_READY;
    lc->hold = 0;
    act(out, HALTER_LC_ACT_PERSIST);
    return HALTER_LC_OK;
}

halter_lc_result_t halter_lc_start(halter_lifecycle_t *lc, uint8_t perms, uint16_t reason,
                                   uint32_t now, const halter_lc_checks_t *chk,
                                   uint32_t new_session_id, halter_lc_output_t *out)
{
    out_reset(out);
    if (!(perms & HALTER_PERM_START)) {
        return HALTER_LC_NOT_AUTHORIZED;
    }
    if (lc->state != HALTER_REC_READY) {
        return HALTER_LC_INVALID_STATE;
    }
    if (!lc->rx.verified || now > lc->rx.start_by_epoch) {
        return HALTER_LC_PRESCRIPTION_INVALID; /* start-by passed: no grace period */
    }
    if (chk == NULL || !chk->rtc_valid) {
        return HALTER_LC_RTC_INVALID;
    }
    if (!checks_pass(chk)) {
        return HALTER_LC_CHECKS_FAILED;
    }
    lc->session_id = new_session_id;
    lc->segment = 0;
    lc->start_epoch = now; /* duration starts at accepted start */
    lc->expiry_epoch = now + lc->rx.duration_s;
    run_segment(lc, out, true);
    emit(out, EV_REC_STARTED, reason);
    return HALTER_LC_OK;
}

halter_lc_result_t halter_lc_pause(halter_lifecycle_t *lc, uint8_t perms, uint16_t reason,
                                   halter_lc_output_t *out)
{
    out_reset(out);
    if (!(perms & HALTER_PERM_PAUSE)) {
        return HALTER_LC_NOT_AUTHORIZED;
    }
    if (lc->state != HALTER_REC_RECORDING) {
        return HALTER_LC_INVALID_STATE;
    }
    lc->state = HALTER_REC_PAUSED;
    lc->hold = 0;
    act(out, HALTER_LC_ACT_STOP_ACQ | HALTER_LC_ACT_PERSIST);
    emit(out, EV_SEGMENT_CLOSED, lc->segment);
    emit(out, EV_REC_PAUSED, reason);
    return HALTER_LC_OK;
}

/* Gates shared by explicit and automatic resume. */
static halter_lc_result_t resume_gates(const halter_lifecycle_t *lc, uint32_t now,
                                       const halter_lc_checks_t *chk)
{
    if (lc->hold & HALTER_HOLD_CRITICAL_FAULT) {
        return HALTER_LC_CRITICAL_FAULT;
    }
    if (!lc->rx.verified || now >= lc->expiry_epoch) {
        return HALTER_LC_PRESCRIPTION_INVALID;
    }
    if (chk == NULL || !chk->rtc_valid) {
        return HALTER_LC_RTC_INVALID;
    }
    if ((lc->hold & HALTER_HOLD_RTC_INVALID) && !lc->time_restored) {
        return HALTER_LC_RTC_INVALID;
    }
    if ((lc->hold & HALTER_HOLD_STORAGE_FULL) && !lc->reclamation_done) {
        return HALTER_LC_STORAGE_FULL;
    }
    if (!checks_pass(chk)) {
        return HALTER_LC_CHECKS_FAILED;
    }
    return HALTER_LC_OK;
}

halter_lc_result_t halter_lc_resume(halter_lifecycle_t *lc, uint8_t perms, uint16_t reason,
                                    uint32_t now, const halter_lc_checks_t *chk,
                                    halter_lc_output_t *out)
{
    out_reset(out);
    if (!(perms & HALTER_PERM_RESUME)) {
        return HALTER_LC_NOT_AUTHORIZED;
    }
    if (lc->state != HALTER_REC_PAUSED && lc->state != HALTER_REC_INTERRUPTED) {
        return HALTER_LC_INVALID_STATE;
    }
    halter_lc_result_t r = resume_gates(lc, now, chk);
    if (r != HALTER_LC_OK) {
        return r;
    }
    run_segment(lc, out, false);
    emit(out, EV_REC_RESUMED, reason);
    return HALTER_LC_OK;
}

halter_lc_result_t halter_lc_stop(halter_lifecycle_t *lc, uint8_t perms, uint16_t reason,
                                  halter_lc_output_t *out)
{
    out_reset(out);
    if (!(perms & HALTER_PERM_STOP)) {
        return HALTER_LC_NOT_AUTHORIZED;
    }
    if (!active_session(lc)) {
        return HALTER_LC_INVALID_STATE;
    }
    finalize(lc, out, EV_REC_STOPPED, reason);
    return HALTER_LC_OK;
}

void halter_lc_tick(halter_lifecycle_t *lc, uint32_t now, bool rtc_valid, halter_lc_output_t *out)
{
    out_reset(out);
    if (!active_session(lc)) {
        return;
    }
    if (!rtc_valid) {
        /* Immediate stop; expiry cannot be judged without valid time. */
        if (!(lc->hold & HALTER_HOLD_RTC_INVALID) || lc->state == HALTER_REC_RECORDING) {
            interrupt(lc, HALTER_HOLD_RTC_INVALID, out);
            emit(out, EV_RTC_INVALID, 0);
        }
        return;
    }
    if (now >= lc->expiry_epoch) {
        finalize(lc, out, EV_PRESCRIPTION_EXPIRED, 0);
    }
}

void halter_lc_condition(halter_lifecycle_t *lc, uint8_t hold, halter_lc_output_t *out)
{
    out_reset(out);
    hold &= (uint8_t)(HALTER_HOLD_STORAGE_FULL | HALTER_HOLD_BATTERY | HALTER_HOLD_CRITICAL_FAULT);
    if (hold == 0u || !active_session(lc)) {
        return;
    }
    interrupt(lc, hold, out);
    if (hold & HALTER_HOLD_STORAGE_FULL) {
        emit(out, EV_STORAGE_FULL_STOP, 0);
    }
    if (hold & HALTER_HOLD_BATTERY) {
        emit(out, EV_BATTERY_CRITICAL, 0);
    }
}

static void try_auto_resume(halter_lifecycle_t *lc, uint32_t now, const halter_lc_checks_t *chk,
                            halter_lc_output_t *out, uint32_t cause)
{
    halter_lc_result_t r = resume_gates(lc, now, chk);
    if (r == HALTER_LC_PRESCRIPTION_INVALID && lc->rx.verified && now >= lc->expiry_epoch &&
        chk != NULL && chk->rtc_valid) {
        finalize(lc, out, EV_PRESCRIPTION_EXPIRED, 0);
        return;
    }
    if (r != HALTER_LC_OK) {
        emit(out, EV_AUTO_RESUME_BLOCKED, (uint32_t)r);
        act(out, HALTER_LC_ACT_PERSIST);
        return;
    }
    run_segment(lc, out, false);
    emit(out, EV_AUTO_RESUMED, cause);
}

void halter_lc_condition_cleared(halter_lifecycle_t *lc, uint8_t hold, uint32_t now,
                                 const halter_lc_checks_t *chk, halter_lc_output_t *out)
{
    out_reset(out);
    hold &= (uint8_t)(HALTER_HOLD_STORAGE_FULL | HALTER_HOLD_BATTERY);
    if (hold == 0u || !(lc->hold & hold)) {
        return;
    }
    if (hold & HALTER_HOLD_STORAGE_FULL) {
        lc->reclamation_done = true; /* caller confirms verified authorized reclamation */
    }
    lc->hold &= (uint8_t)~(hold & ~HALTER_HOLD_STORAGE_FULL);
    if (lc->state == HALTER_REC_INTERRUPTED) {
        try_auto_resume(lc, now, chk, out, hold);
    } else {
        act(out, HALTER_LC_ACT_PERSIST); /* PAUSED: manual pause still needs explicit resume */
    }
}

halter_lc_result_t halter_lc_time_restored(halter_lifecycle_t *lc, uint8_t perms, uint32_t now,
                                           halter_lc_output_t *out)
{
    out_reset(out);
    (void)now;
    if (!(perms & HALTER_PERM_SET_TIME)) {
        return HALTER_LC_NOT_AUTHORIZED;
    }
    emit(out, EV_TIME_CORRECTED, 0);
    if (lc->hold & HALTER_HOLD_RTC_INVALID) {
        lc->time_restored = true; /* expiry is not extended: expiry_epoch is unchanged */
        act(out, HALTER_LC_ACT_PERSIST);
    }
    return HALTER_LC_OK;
}

halter_lc_result_t halter_lc_clear_fault(halter_lifecycle_t *lc, uint8_t perms,
                                         halter_lc_output_t *out)
{
    out_reset(out);
    if (!(perms & HALTER_PERM_SERVICE)) {
        return HALTER_LC_NOT_AUTHORIZED;
    }
    if (!(lc->hold & HALTER_HOLD_CRITICAL_FAULT)) {
        return HALTER_LC_INVALID_STATE;
    }
    lc->hold &= (uint8_t)~HALTER_HOLD_CRITICAL_FAULT;
    act(out, HALTER_LC_ACT_PERSIST);
    return HALTER_LC_OK;
}

void halter_lc_on_boot(halter_lifecycle_t *lc, bool recovery_ok, uint32_t now,
                       const halter_lc_checks_t *chk, halter_lc_output_t *out)
{
    out_reset(out);
    bool rtc = chk != NULL && chk->rtc_valid;
    if (lc->state == HALTER_REC_RECORDING) {
        /* Reset/power loss during recording: the segment ended at the reset. */
        lc->state = HALTER_REC_INTERRUPTED;
        lc->hold = HALTER_HOLD_RESET;
        emit(out, EV_SEGMENT_CLOSED, lc->segment);
    }
    if (!active_session(lc)) {
        return;
    }
    if (!recovery_ok) {
        lc->hold |= HALTER_HOLD_RECOVERY;
    }
    if (!rtc) {
        if (!(lc->hold & HALTER_HOLD_RTC_INVALID)) {
            lc->hold |= HALTER_HOLD_RTC_INVALID;
            lc->time_restored = false;
            emit(out, EV_RTC_INVALID, 0);
        }
        act(out, HALTER_LC_ACT_PERSIST);
        return;
    }
    if (now >= lc->expiry_epoch) {
        finalize(lc, out, EV_PRESCRIPTION_EXPIRED, 0);
        return;
    }
    /* Only a reset-interrupted (or battery-held, now OK) session may resume by itself. */
    if (lc->state == HALTER_REC_INTERRUPTED && (lc->hold & HALTER_HOLD_RESET)) {
        if (lc->hold & HALTER_HOLD_RECOVERY) {
            emit(out, EV_AUTO_RESUME_BLOCKED, HALTER_HOLD_RECOVERY);
            act(out, HALTER_LC_ACT_PERSIST);
            return;
        }
        lc->hold &= (uint8_t)~HALTER_HOLD_RESET;
        try_auto_resume(lc, now, chk, out, HALTER_HOLD_RESET);
        return;
    }
    act(out, HALTER_LC_ACT_PERSIST);
}

void halter_lc_ble_link(halter_lifecycle_t *lc, bool connected, halter_lc_output_t *out)
{
    (void)lc;
    (void)connected;
    out_reset(out); /* no state change, no action, no event */
}

void halter_lc_serialize(const halter_lifecycle_t *lc, uint8_t out[HALTER_LC_STATE_SIZE])
{
    uint8_t hold = (uint8_t)((lc->hold & HOLD_MASK) | (lc->time_restored ? HOLD_FLAG_TIME_RESTORED : 0u) |
                             (lc->reclamation_done ? HOLD_FLAG_RECLAIMED : 0u));
    out[0] = (uint8_t)lc->state;
    out[1] = hold;
    halter_put_le16(out + 2, lc->segment);
    halter_put_le32(out + 4, lc->session_id);
    halter_put_le32(out + 8, lc->start_epoch);
    halter_put_le32(out + 12, lc->expiry_epoch);
}

halter_status_t halter_lc_deserialize(halter_lifecycle_t *lc, const uint8_t in[HALTER_LC_STATE_SIZE])
{
    if (in[0] > (uint8_t)HALTER_REC_FINALIZED) {
        return HALTER_ERR_FORMAT;
    }
    lc->state = (halter_rec_state_t)in[0];
    lc->hold = (uint8_t)(in[1] & HOLD_MASK);
    lc->time_restored = (in[1] & HOLD_FLAG_TIME_RESTORED) != 0u;
    lc->reclamation_done = (in[1] & HOLD_FLAG_RECLAIMED) != 0u;
    lc->segment = halter_get_le16(in + 2);
    lc->session_id = halter_get_le32(in + 4);
    lc->start_epoch = halter_get_le32(in + 8);
    lc->expiry_epoch = halter_get_le32(in + 12);
    return HALTER_OK;
}

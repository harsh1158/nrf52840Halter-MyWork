/* WBS 6.1 (host): recording lifecycle, required and forbidden transitions. */
#include <string.h>

#include "test_harness.h"

#include "halter/app/lifecycle.h"

#define T0 1800000000u /* UTC seconds */
#define DAY 86400u
#define ALL 0x3Fu      /* test-only permission set: all permissions */

static halter_lifecycle_t lc;
static halter_lc_output_t o;
static const halter_lc_checks_t OK_CHK = {true, true, true, true, true, true};

static bool has_event(uint16_t code)
{
    for (unsigned i = 0; i < o.event_count; i++) {
        if (o.event_code[i] == code) {
            return true;
        }
    }
    return false;
}

/* Provisioned, started at T0, 7-day prescription, start-by T0 + 1 day. */
static void recording(void)
{
    halter_lc_init(&lc);
    halter_prescription_t rx = {.verified = true, .assignment_id = 42,
                                .start_by_epoch = T0 + DAY, .duration_s = 7u * DAY};
    CHECK_EQ(halter_lc_provision(&lc, ALL, &rx, &o), HALTER_LC_OK);
    CHECK_EQ(halter_lc_start(&lc, ALL, 1, T0, &OK_CHK, 9, &o), HALTER_LC_OK);
}

/* Simulated reset: only the serialized state survives (prescription restored separately). */
static void reboot(bool recovery_ok, uint32_t now, const halter_lc_checks_t *chk)
{
    uint8_t s[HALTER_LC_STATE_SIZE];
    halter_prescription_t rx = lc.rx;
    halter_lc_serialize(&lc, s);
    halter_lc_init(&lc);
    CHECK_EQ(halter_lc_deserialize(&lc, s), HALTER_OK);
    lc.rx = rx;
    halter_lc_on_boot(&lc, recovery_ok, now, chk, &o);
}

static void test_start_rules(void)
{
    halter_lc_init(&lc);
    CHECK_EQ(halter_lc_start(&lc, ALL, 1, T0, &OK_CHK, 9, &o), HALTER_LC_INVALID_STATE); /* no rx */
    halter_prescription_t rx = {.verified = false, .start_by_epoch = T0 + DAY, .duration_s = DAY};
    CHECK_EQ(halter_lc_provision(&lc, ALL, &rx, &o), HALTER_LC_PRESCRIPTION_INVALID);
    rx.verified = true;
    CHECK_EQ(halter_lc_provision(&lc, HALTER_PERM_START, &rx, &o), HALTER_LC_NOT_AUTHORIZED);
    CHECK_EQ(halter_lc_provision(&lc, ALL, &rx, &o), HALTER_LC_OK);
    CHECK_EQ(lc.state, HALTER_REC_READY);

    CHECK_EQ(halter_lc_start(&lc, HALTER_PERM_STOP, 1, T0, &OK_CHK, 9, &o), HALTER_LC_NOT_AUTHORIZED);
    CHECK_EQ(halter_lc_start(&lc, ALL, 1, T0 + DAY + 1u, &OK_CHK, 9, &o),
             HALTER_LC_PRESCRIPTION_INVALID); /* start-by passed, no grace */
    halter_lc_checks_t c = OK_CHK;
    c.rtc_valid = false;
    CHECK_EQ(halter_lc_start(&lc, ALL, 1, T0, &c, 9, &o), HALTER_LC_RTC_INVALID);
    c = OK_CHK;
    c.contact_ok = false;
    CHECK_EQ(halter_lc_start(&lc, ALL, 1, T0, &c, 9, &o), HALTER_LC_CHECKS_FAILED);
    CHECK_EQ(lc.state, HALTER_REC_READY);

    CHECK_EQ(halter_lc_start(&lc, ALL, 1, T0 + DAY, &OK_CHK, 9, &o), HALTER_LC_OK); /* at deadline */
    CHECK_EQ(lc.state, HALTER_REC_RECORDING);
    CHECK_EQ(lc.expiry_epoch, T0 + 2u * DAY); /* duration from accepted start */
    CHECK(o.actions & HALTER_LC_ACT_START_ACQ);
    CHECK(has_event(0x0101));
    CHECK_EQ(halter_lc_start(&lc, ALL, 1, T0 + DAY, &OK_CHK, 9, &o), HALTER_LC_INVALID_STATE);
}

static void test_pause_resume_segments(void)
{
    recording();
    CHECK_EQ(lc.segment, 0);
    CHECK_EQ(halter_lc_pause(&lc, HALTER_PERM_RESUME, 7, &o), HALTER_LC_NOT_AUTHORIZED);
    CHECK_EQ(halter_lc_pause(&lc, ALL, 7, &o), HALTER_LC_OK);
    CHECK_EQ(lc.state, HALTER_REC_PAUSED);
    CHECK(o.actions & HALTER_LC_ACT_STOP_ACQ);
    CHECK(has_event(0x0108) && has_event(0x0102));
    CHECK_EQ(halter_lc_pause(&lc, ALL, 7, &o), HALTER_LC_INVALID_STATE);
    CHECK_EQ(halter_lc_resume(&lc, ALL, 8, T0 + 100u, &OK_CHK, &o), HALTER_LC_OK);
    CHECK_EQ(lc.state, HALTER_REC_RECORDING);
    CHECK_EQ(lc.segment, 1); /* new segment, same session */
    CHECK_EQ(lc.session_id, 9);
    CHECK(has_event(0x0103));
    CHECK_EQ(halter_lc_resume(&lc, ALL, 8, T0 + 100u, &OK_CHK, &o), HALTER_LC_INVALID_STATE);
}

static void test_stop_is_final(void)
{
    recording();
    CHECK_EQ(halter_lc_stop(&lc, HALTER_PERM_PAUSE, 3, &o), HALTER_LC_NOT_AUTHORIZED);
    CHECK_EQ(halter_lc_stop(&lc, ALL, 3, &o), HALTER_LC_OK);
    CHECK_EQ(lc.state, HALTER_REC_FINALIZED);
    CHECK(o.actions & HALTER_LC_ACT_STOP_ACQ);
    CHECK_EQ(halter_lc_resume(&lc, ALL, 8, T0 + 10u, &OK_CHK, &o), HALTER_LC_INVALID_STATE);
    CHECK_EQ(halter_lc_start(&lc, ALL, 1, T0 + 10u, &OK_CHK, 10, &o), HALTER_LC_INVALID_STATE);
    reboot(true, T0 + 20u, &OK_CHK);
    CHECK_EQ(lc.state, HALTER_REC_FINALIZED); /* no restart after power returns */
    CHECK_EQ(o.actions & HALTER_LC_ACT_START_ACQ, 0);
}

static void test_expiry(void)
{
    recording();
    halter_lc_tick(&lc, T0 + 7u * DAY - 1u, true, &o);
    CHECK_EQ(lc.state, HALTER_REC_RECORDING);
    halter_lc_tick(&lc, T0 + 7u * DAY, true, &o);
    CHECK_EQ(lc.state, HALTER_REC_FINALIZED);
    CHECK(has_event(0x0105));
    CHECK(o.actions & HALTER_LC_ACT_STOP_ACQ);

    /* Paused session expires too. */
    recording();
    CHECK_EQ(halter_lc_pause(&lc, ALL, 7, &o), HALTER_LC_OK);
    halter_lc_tick(&lc, T0 + 8u * DAY, true, &o);
    CHECK_EQ(lc.state, HALTER_REC_FINALIZED);
}

static void test_rtc_invalid(void)
{
    recording();
    halter_lc_tick(&lc, T0 + 50u, false, &o);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED);
    CHECK(o.actions & HALTER_LC_ACT_STOP_ACQ); /* immediate stop */
    CHECK(has_event(0x0501));
    /* RTC valid again is not enough: authorized time restoration + explicit resume. */
    CHECK_EQ(halter_lc_resume(&lc, ALL, 8, T0 + 60u, &OK_CHK, &o), HALTER_LC_RTC_INVALID);
    reboot(true, T0 + 70u, &OK_CHK);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED); /* no automatic resume */
    CHECK_EQ(halter_lc_time_restored(&lc, HALTER_PERM_START, T0 + 80u, &o), HALTER_LC_NOT_AUTHORIZED);
    CHECK_EQ(halter_lc_time_restored(&lc, ALL, T0 + 80u, &o), HALTER_LC_OK);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED); /* restoration does not resume */
    CHECK_EQ(lc.expiry_epoch, T0 + 7u * DAY);   /* not extended */
    CHECK_EQ(halter_lc_resume(&lc, ALL, 8, T0 + 90u, &OK_CHK, &o), HALTER_LC_OK);
    CHECK_EQ(lc.state, HALTER_REC_RECORDING);
    CHECK_EQ(lc.segment, 1);
}

static void test_storage_full(void)
{
    recording();
    halter_lc_condition(&lc, HALTER_HOLD_STORAGE_FULL, &o);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED);
    CHECK(has_event(0x0303));
    CHECK_EQ(halter_lc_resume(&lc, ALL, 8, T0 + 10u, &OK_CHK, &o), HALTER_LC_STORAGE_FULL);
    reboot(true, T0 + 20u, &OK_CHK);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED); /* reboot does not clear storage full */
    /* After verified authorized reclamation: automatic resume of the same assignment. */
    halter_lc_condition_cleared(&lc, HALTER_HOLD_STORAGE_FULL, T0 + 30u, &OK_CHK, &o);
    CHECK_EQ(lc.state, HALTER_REC_RECORDING);
    CHECK(has_event(0x0106));
    CHECK_EQ(lc.segment, 1);
}

static void test_battery(void)
{
    recording();
    halter_lc_condition(&lc, HALTER_HOLD_BATTERY, &o);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED);
    /* Charging done but contact not validated: blocked, stays interrupted. */
    halter_lc_checks_t c = OK_CHK;
    c.contact_ok = false;
    halter_lc_condition_cleared(&lc, HALTER_HOLD_BATTERY, T0 + 10u, &c, &o);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED);
    CHECK(has_event(0x0107));
    CHECK_EQ(halter_lc_resume(&lc, ALL, 8, T0 + 20u, &OK_CHK, &o), HALTER_LC_OK);
}

static void test_critical_fault(void)
{
    recording();
    halter_lc_condition(&lc, HALTER_HOLD_CRITICAL_FAULT, &o);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED);
    CHECK_EQ(halter_lc_resume(&lc, ALL, 8, T0 + 10u, &OK_CHK, &o), HALTER_LC_CRITICAL_FAULT);
    reboot(true, T0 + 20u, &OK_CHK);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED);
    CHECK_EQ(halter_lc_clear_fault(&lc, HALTER_PERM_STOP, &o), HALTER_LC_NOT_AUTHORIZED);
    CHECK_EQ(halter_lc_clear_fault(&lc, ALL, &o), HALTER_LC_OK);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED); /* clearing does not resume */
    CHECK_EQ(halter_lc_resume(&lc, ALL, 8, T0 + 30u, &OK_CHK, &o), HALTER_LC_OK);
}

static void test_reset_auto_resume(void)
{
    /* Reset during recording, all checks pass: automatic resume, new segment. */
    recording();
    reboot(true, T0 + 100u, &OK_CHK);
    CHECK_EQ(lc.state, HALTER_REC_RECORDING);
    CHECK_EQ(lc.segment, 1);
    CHECK(has_event(0x0106));
    CHECK(o.actions & HALTER_LC_ACT_START_ACQ);

    /* Storage recovery incomplete: blocked. */
    recording();
    reboot(false, T0 + 100u, &OK_CHK);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED);
    CHECK(has_event(0x0107));

    /* RTC invalid at boot: blocked, needs authorized restoration + resume. */
    recording();
    halter_lc_checks_t c = OK_CHK;
    c.rtc_valid = false;
    reboot(true, T0 + 100u, &c);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED);
    CHECK(lc.hold & HALTER_HOLD_RTC_INVALID);

    /* Expired while off: finalized, not resumed. */
    recording();
    reboot(true, T0 + 8u * DAY, &OK_CHK);
    CHECK_EQ(lc.state, HALTER_REC_FINALIZED);
    CHECK(has_event(0x0105));

    /* A device check fails at boot (e.g. AFE): blocked. */
    recording();
    c = OK_CHK;
    c.afe_ok = false;
    reboot(true, T0 + 100u, &c);
    CHECK_EQ(lc.state, HALTER_REC_INTERRUPTED);
    CHECK(has_event(0x0107));
}

static void test_manual_pause_survives_reset(void)
{
    recording();
    CHECK_EQ(halter_lc_pause(&lc, ALL, 7, &o), HALTER_LC_OK);
    reboot(true, T0 + 100u, &OK_CHK);
    CHECK_EQ(lc.state, HALTER_REC_PAUSED); /* manual pause blocks automatic resume */
    CHECK_EQ(o.actions & HALTER_LC_ACT_START_ACQ, 0);
}

static void test_ble_link_never_changes_state(void)
{
    recording();
    halter_lc_ble_link(&lc, false, &o);
    CHECK_EQ(lc.state, HALTER_REC_RECORDING); /* disconnect: keep recording */
    CHECK_EQ(o.actions, 0);
    CHECK_EQ(halter_lc_stop(&lc, ALL, 3, &o), HALTER_LC_OK);
    halter_lc_ble_link(&lc, true, &o);
    CHECK_EQ(lc.state, HALTER_REC_FINALIZED); /* reconnect: no resume */
    CHECK_EQ(o.actions, 0);
}

static void test_serialization(void)
{
    recording();
    halter_lc_condition(&lc, HALTER_HOLD_STORAGE_FULL, &o);
    lc.reclamation_done = true;
    uint8_t s[HALTER_LC_STATE_SIZE];
    halter_lc_serialize(&lc, s);
    halter_lifecycle_t r;
    halter_lc_init(&r);
    CHECK_EQ(halter_lc_deserialize(&r, s), HALTER_OK);
    CHECK(r.state == lc.state && r.hold == lc.hold && r.segment == lc.segment &&
          r.session_id == lc.session_id && r.start_epoch == lc.start_epoch &&
          r.expiry_epoch == lc.expiry_epoch && r.reclamation_done && !r.time_restored);
    s[0] = 9;
    CHECK_EQ(halter_lc_deserialize(&r, s), HALTER_ERR_FORMAT);
}

int main(void)
{
    RUN(test_start_rules);
    RUN(test_pause_resume_segments);
    RUN(test_stop_is_final);
    RUN(test_expiry);
    RUN(test_rtc_invalid);
    RUN(test_storage_full);
    RUN(test_battery);
    RUN(test_critical_fault);
    RUN(test_reset_auto_resume);
    RUN(test_manual_pause_survives_reset);
    RUN(test_ble_link_never_changes_state);
    RUN(test_serialization);
    return TEST_RESULT();
}

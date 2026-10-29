/*
 * HALTER application orchestrator (WBS 6.1/5.2/7.1 integration, engineering build).
 *
 * Sample source -> acquisition -> storage worker -> NAND; lifecycle state machine
 * restored from and persisted to the storage checkpoint; lifecycle events written
 * to the NAND event ring; BLE commands for recording control and time.
 *
 * ENGINEERING STAND-INS (CONFIG_HALTER_ENGINEERING_BUILD only):
 * - sample source is a test signal (ADS1293 not available, HB-12);
 * - prescription is a fixed test prescription (signed format OPEN);
 * - authorization grants all permissions (production authorization OPEN);
 * - AFE/contact/battery checks report OK for the test source;
 * - wall time comes only from SET_TIME over BLE: no RTC on this board, so time is
 *   invalid after every reset (which correctly blocks automatic resume).
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <nrfx.h>

#include "drivers/spi_nand.h"
#include "halter/acq/acquisition.h"
#include "halter/app/config.h"
#include "halter/app/lifecycle.h"
#include "halter/app/profile.h"
#include "halter/ble/ble_proto.h"
#include "halter/storage/storage.h"
#include "halter/usb/export_server.h"
#include "halter/util/le.h"
#include "kv_nvs.h"

LOG_MODULE_REGISTER(halter_app, LOG_LEVEL_INF);

#ifndef CONFIG_HALTER_ENGINEERING_BUILD
#error "app.c contains engineering stand-ins; production build needs approved security design"
#endif

#define TEST_PERMS 0x3Fu       /* test-only authorization: all permissions */

/* BLE result codes for lifecycle results (ICD section 10). */
static const uint16_t k_lc_to_ble[] = {
    [HALTER_LC_OK] = 0x0000,
    [HALTER_LC_NOT_AUTHORIZED] = 0x0201,
    [HALTER_LC_INVALID_STATE] = 0x0300,
    [HALTER_LC_PRESCRIPTION_INVALID] = 0x0301,
    [HALTER_LC_RTC_INVALID] = 0x0302,
    [HALTER_LC_CHECKS_FAILED] = 0x0300,
    [HALTER_LC_CRITICAL_FAULT] = 0x0303,
    [HALTER_LC_STORAGE_FULL] = 0x0305,
};

static halter_storage_t g_st;
static halter_nand_t g_nand;
static halter_kv_t g_kv;
static bool g_storage_ok;
static K_MUTEX_DEFINE(g_storage_lock); /* one storage user at a time (single writer) */

static halter_config_t g_cfg;       /* service configuration (internal flash key 0x0004) */
static halter_profile_in_t g_base;  /* geometry and stall budget for profiles */
static halter_profile_t g_profile;  /* numbers derived from g_cfg (profile.h) */
static halter_lifecycle_t g_lc;
static halter_cfg_result_t config_command(void *ctx, bool set, const uint8_t *req, size_t len,
                                          uint8_t *res, size_t cap, size_t *res_len);
static halter_acq_t g_acq;
static volatile bool g_acq_running;
static K_SEM_DEFINE(g_page_sem, 0, 1);
static uint64_t g_sample_n;   /* samples since boot (test source) */
static uint32_t g_drdy;       /* models the hardware DRDY counter */
static uint64_t g_session_frames;
static uint32_t g_pages_written;
static uint16_t g_last_reason;
static volatile bool g_ready; /* storage mounted and lifecycle restored */

/* Session record for the current session (internal flash, NAND v0.6 s6). */
static halter_session_record_t g_rec;
static halter_export_server_t g_export;
static uint64_t g_device_uid;

static void save_rec_locked(void);

/* Time: only from SET_TIME (no RTC). */
static bool g_time_valid;
static int64_t g_time_offset_ms; /* UTC ms = uptime ms + offset */

static uint32_t now_s(void)
{
    return g_time_valid ? (uint32_t)((k_uptime_get() + g_time_offset_ms) / 1000) : 0u;
}

static const halter_prescription_t k_test_rx = {
    .verified = true, .assignment_id = 1, .start_by_epoch = 0xFFFFFFFFu, .duration_s = 7u * 86400u};

/* Engineering test signal (same table as the BLE live test tool expects). */
static const int16_t k_sine64[64] = {
    0,     1138,  2266,  3375,  4455,  5496,  6489,  7426,  8297,  9096,  9815,
    10446, 10984, 11423, 11760, 11991, 12116, 12133, 12042, 11846, 11546, 11146,
    10650, 10063, 9392,  8644,  7826,  6948,  6020,  5051,  4052,  3034,  2007,
    984,   -26,   -1030, -2024, -3001, -3954, -4874, -5754, -6586, -7364, -8079,
    -8726, -9298, -9790, -10197, -10514, -10739, -10869, -10903, -10841, -10684,
    -10432, -10088, -9656, -9137, -8536, -7858, -7106, -6286, -5404, -4466};

static int32_t test_signal_raw(uint64_t n)
{
    return k_sine64[(uint32_t)((n * 64u * 3u) / 800u) % 64u];
}

static halter_lc_checks_t checks(void)
{
    halter_lc_checks_t c = {
        .rtc_valid = g_time_valid,
        .storage_ready = g_storage_ok && !g_st.fault && !g_st.ecg_full,
        .battery_ok = true, /* USB powered; battery monitoring OPEN (OQ-009) */
        .afe_ok = true,     /* test signal source */
        .contact_ok = true, /* test signal source */
        .health_ok = g_storage_ok,
    };
    return c;
}

/* ---- storage helpers (call with g_storage_lock held) ---- */

static void persist_locked(void)
{
    uint8_t s[HALTER_LC_STATE_SIZE];
    halter_lc_serialize(&g_lc, s);
    if (halter_storage_checkpoint(&g_st, s) != HALTER_OK) {
        LOG_ERR("checkpoint write failed");
    }
}

static void write_events_locked(const halter_lc_output_t *o)
{
    if (o->event_count == 0u || !g_storage_ok) {
        return;
    }
    halter_page_header_t h = {0};
    halter_event_t ev[HALTER_LC_MAX_EVENTS];
    uint32_t now = now_s();
    h.page_type = HALTER_PAGE_TYPE_EVENT;
    h.status = g_time_valid ? 0x10u : 0u;
    h.battery_percent = HALTER_PERCENT_UNKNOWN;
    h.flash_good_percent = HALTER_PERCENT_UNKNOWN;
    h.session_id = g_lc.session_id;
    h.epoch_seconds = now;
    h.event_count = o->event_count;
    for (uint8_t i = 0; i < o->event_count; i++) {
        ev[i].code = o->event_code[i];
        ev[i].time_ref = 0;
        ev[i].data = o->event_data[i];
    }
    halter_status_t s = halter_storage_write(&g_st, &h, NULL, 0, ev, false);
    if (s != HALTER_OK) {
        LOG_WRN("event page not written: %d (events remain in log only)", s);
    }
}

/* ---- acquisition start/stop ---- */

static void start_acq_locked(void)
{
    g_acq_running = false;
    halter_acq_config_t c = {.page_size = g_nand.geometry.page_size,
                             .session_id = g_lc.session_id, .period_ns = g_profile.afe.period_ns,
                             .adcmax = g_profile.afe.adcmax,
                             .staging_frames = g_profile.staging_frames,
                             .start_epoch_ms = (uint64_t)(k_uptime_get() + g_time_offset_ms)};
    unsigned key = irq_lock();
    (void)halter_acq_init(&g_acq, &c);
    halter_acq_status_t st = {.status = 0x18u, /* RTC valid, USB power */
                              .battery_percent = HALTER_PERCENT_UNKNOWN,
                              .flash_good_percent = 100};
    halter_acq_set_status(&g_acq, &st);
    g_drdy = 0;
    g_acq_running = true;
    irq_unlock(key);
    (void)halter_storage_set_recording(&g_st, true);
    if (g_rec.session_id == g_lc.session_id &&
        (g_rec.period_us != g_profile.period_us || g_rec.lead_mode != g_cfg.lead_mode)) {
        g_rec.lead_mode = g_cfg.lead_mode; /* the session records the profile it was recorded with */
        g_rec.period_us = (uint16_t)g_profile.period_us;
        save_rec_locked();
    }
    LOG_INF("acquisition started: session %u segment %u", g_lc.session_id, g_lc.segment);
}

static void stop_acq_locked(void)
{
    g_acq_running = false;
    unsigned key = irq_lock();
    (void)halter_acq_flush(&g_acq);
    irq_unlock(key);
    /* Write the final page(s) here (lock already held). */
    halter_acq_page_t *p;
    while ((p = halter_acq_pending_page(&g_acq)) != NULL) {
        halter_page_header_t h = p->hdr;
        if (halter_storage_write(&g_st, &h, p->samples, p->frames * 3u, p->events, true) == HALTER_OK) {
            g_pages_written++;
        }
        key = irq_lock();
        halter_acq_page_done(&g_acq);
        irq_unlock(key);
    }
    (void)halter_storage_set_recording(&g_st, false);
    if (g_rec.session_id == g_lc.session_id && g_rec.first_page != 0xFFFFFFFFu) {
        g_rec.last_page = g_st.last_page;
        g_rec.end_epoch = now_s();
        g_rec.frames = (uint32_t)g_session_frames;
        g_rec.missed = g_acq.total_missed;
        save_rec_locked();
    }
    LOG_INF("acquisition stopped: %u pages written this boot, %u samples this session",
            g_pages_written, (uint32_t)g_session_frames);
}

static uint16_t rec_key(uint32_t session)
{
    return (uint16_t)(HALTER_KV_KEY_SESSION_BASE + (session % HALTER_SESSION_RECORDS));
}

static void save_rec_locked(void)
{
    uint8_t b[HALTER_SESSION_RECORD_SIZE];
    halter_session_record_encode(&g_rec, b);
    if (g_rec.session_id != 0u &&
        g_st.kv.ops->write(g_st.kv.ctx, rec_key(g_rec.session_id), b, sizeof(b)) != HALTER_OK) {
        LOG_ERR("session record write failed");
    }
}

static void load_rec(uint32_t session)
{
    uint8_t b[HALTER_SESSION_RECORD_SIZE];
    size_t len = 0;
    memset(&g_rec, 0, sizeof(g_rec));
    if (session != 0u &&
        g_st.kv.ops->read(g_st.kv.ctx, rec_key(session), b, sizeof(b), &len) == HALTER_OK &&
        len == sizeof(b)) {
        (void)halter_session_record_decode(&g_rec, b);
        if (g_rec.session_id != session) {
            memset(&g_rec, 0, sizeof(g_rec));
        }
    }
}

/* Last written ECG page from the storage cursor (after recovery). */
static uint32_t last_written_page(void)
{
    if (g_st.ecg_index > 0u) {
        return (uint32_t)g_st.ecg_block * g_st.pages_per_block + g_st.ecg_index - 1u;
    }
    return g_st.ecg_block > g_st.first_ecg ? (uint32_t)g_st.ecg_block * g_st.pages_per_block - 1u : 0u;
}

/* Apply lifecycle outputs: acquisition, events, persistence. */
static void apply(const halter_lc_output_t *o)
{
    k_mutex_lock(&g_storage_lock, K_FOREVER);
    if (o->actions & HALTER_LC_ACT_STOP_ACQ) {
        stop_acq_locked();
    }
    write_events_locked(o);
    if (o->actions & HALTER_LC_ACT_PERSIST) {
        persist_locked();
    }
    if (o->actions & HALTER_LC_ACT_START_ACQ) {
        start_acq_locked(); /* under the lock: a configuration change cannot interleave */
    }
    k_mutex_unlock(&g_storage_lock);
    for (uint8_t i = 0; i < o->event_count; i++) {
        LOG_INF("event 0x%04x data %u", o->event_code[i], o->event_data[i]);
    }
}

/* ---- sample tick (ISR) and storage worker ---- */

extern void halter_ble_live_push(uint64_t n, int32_t raw);

static void sample_tick(struct k_timer *t)
{
    ARG_UNUSED(t);
    uint64_t n = g_sample_n++;
    int32_t raw = test_signal_raw(n);
    halter_ble_live_push(n, raw);
    if (!g_acq_running) {
        return;
    }
    g_drdy++;
    halter_status_t s = halter_acq_on_sample(&g_acq, (uint32_t)(raw + (int32_t)(g_profile.afe.adcmax / 2u)), g_drdy);
    if (s == HALTER_OK) {
        g_session_frames++;
    } else {
        g_acq_running = false; /* staging limit: storage stalled; worker raises the fault */
    }
    if (halter_acq_pending_page(&g_acq) != NULL) {
        k_sem_give(&g_page_sem);
    }
}
K_TIMER_DEFINE(sample_timer, sample_tick, NULL);

static void storage_worker(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    for (;;) {
        k_sem_take(&g_page_sem, K_FOREVER);
        halter_lc_output_t o = {0};
        bool stalled = false;
        k_mutex_lock(&g_storage_lock, K_FOREVER);
        halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
        if (p != NULL) {
            halter_page_header_t h = p->hdr;
            halter_status_t s = halter_storage_write(&g_st, &h, p->samples, p->frames * 3u,
                                                     p->events, false);
            unsigned key = irq_lock();
            halter_acq_page_done(&g_acq);
            irq_unlock(key);
            if (s == HALTER_OK) {
                g_pages_written++;
                if (g_rec.session_id == g_lc.session_id && g_rec.first_page == 0xFFFFFFFFu) {
                    g_rec.first_page = g_st.last_page;
                    g_rec.last_page = g_st.last_page;
                    save_rec_locked();
                }
            } else if (s == HALTER_ERR_FULL) {
                halter_lc_condition(&g_lc, HALTER_HOLD_STORAGE_FULL, &o);
            } else {
                LOG_ERR("page write failed: %d", s);
                halter_lc_condition(&g_lc, HALTER_HOLD_CRITICAL_FAULT, &o);
            }
        }
        stalled = !g_acq_running && g_lc.state == HALTER_REC_RECORDING;
        k_mutex_unlock(&g_storage_lock);
        if (stalled) {
            LOG_ERR("staging limit reached: storage stall");
            halter_lc_condition(&g_lc, HALTER_HOLD_CRITICAL_FAULT, &o);
        }
        if (o.actions != 0u || o.event_count != 0u) {
            apply(&o);
        }
    }
}
K_THREAD_DEFINE(storage_tid, 3072, storage_worker, NULL, NULL, NULL, 6, 0, 0);

/* ---- periodic lifecycle tick ---- */

static void lc_tick_fn(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(lc_tick_work, lc_tick_fn);

static void lc_tick_fn(struct k_work *w)
{
    ARG_UNUSED(w);
    halter_lc_output_t o;
    halter_lc_tick(&g_lc, now_s(), g_time_valid, &o);
    if (o.actions != 0u || o.event_count != 0u) {
        apply(&o);
    }
    k_work_schedule(&lc_tick_work, K_SECONDS(1));
}

/* ---- BLE-facing API ---- */

uint8_t halter_app_recording_state(void)
{
    switch (g_lc.state) {
    case HALTER_REC_RECORDING:
        return 1;
    case HALTER_REC_PAUSED:
        return 2;
    case HALTER_REC_FINALIZED:
        return 3;
    case HALTER_REC_INTERRUPTED:
        return 4; /* RECOVERY_REQUIRED: needs an action to continue */
    default:
        return 0;
    }
}

static uint16_t lc_result(halter_lc_result_t r, const halter_lc_output_t *o)
{
    if (r == HALTER_LC_OK) {
        apply(o);
    }
    return k_lc_to_ble[r];
}

/* Returns a BLE result code; fills res/res_len for commands with a result payload. */
uint16_t halter_app_command(uint16_t opcode, const uint8_t *p, uint16_t plen, uint8_t *res,
                            uint16_t *res_len)
{
    halter_lc_output_t o = {0};
    halter_lc_checks_t chk = checks();
    *res_len = 0;
    if (!g_ready) {
        return 0x0401; /* ERR_BUSY: state not restored yet; never act on default state */
    }
    switch (opcode) {
    case 0x0010: { /* GET_RECORDING_STATE (ICD 4.3, 56 bytes) */
        memset(res, 0, 56);
        uint32_t now = now_s();
        res[0] = halter_app_recording_state();
        res[1] = 1;
        halter_put_le16(res + 2, g_last_reason);
        halter_put_le32(res + 4, g_lc.rx.assignment_id);
        halter_put_le32(res + 12, g_lc.session_id);
        halter_put_le32(res + 20, g_lc.segment);
        halter_put_le16(res + 28, (uint16_t)(g_lc.session_id ? g_lc.segment + 1u : 0u));
        halter_put_le32(res + 32, g_lc.start_epoch);
        halter_put_le32(res + 40, (uint32_t)g_session_frames);
        halter_put_le32(res + 48, g_acq.total_missed);
        halter_put_le32(res + 52, (g_time_valid && g_lc.expiry_epoch > now) ? g_lc.expiry_epoch - now
                                                                             : 0xFFFFFFFFu);
        *res_len = 56;
        return 0;
    }
    case 0x0011: /* START_RECORDING */
    case 0x0012: /* PAUSE_RECORDING */
    case 0x0013: /* RESUME_RECORDING */
    case 0x0014: { /* STOP_RECORDING */
        if (plen != 2u) {
            return 0x0100;
        }
        uint16_t reason = halter_get_le16(p);
        halter_lc_result_t r;
        if (opcode == 0x0011) {
            r = halter_lc_start(&g_lc, TEST_PERMS, reason, now_s(), &chk, g_lc.session_id + 1u, &o);
            if (r == HALTER_LC_OK) {
                g_session_frames = 0;
                k_mutex_lock(&g_storage_lock, K_FOREVER);
                memset(&g_rec, 0, sizeof(g_rec));
                g_rec.session_id = g_lc.session_id;
                g_rec.start_epoch = now_s();
                g_rec.first_page = 0xFFFFFFFFu;
                save_rec_locked();
                k_mutex_unlock(&g_storage_lock);
            }
        } else if (opcode == 0x0012) {
            r = halter_lc_pause(&g_lc, TEST_PERMS, reason, &o);
        } else if (opcode == 0x0013) {
            r = halter_lc_resume(&g_lc, TEST_PERMS, reason, now_s(), &chk, &o);
        } else {
            r = halter_lc_stop(&g_lc, TEST_PERMS, reason, &o);
        }
        if (r == HALTER_LC_OK) {
            g_last_reason = reason;
        }
        LOG_INF("command 0x%04x reason %u -> lifecycle result %d, state %d", opcode, reason, r,
                g_lc.state);
        return lc_result(r, &o);
    }
    case 0x0030:   /* GET_CONFIGURATION */
    case 0x0031: { /* SET_CONFIGURATION */
        static const uint16_t k_res[] = {
            [HALTER_CFG_OK] = 0x0000,
            [HALTER_CFG_BAD_LENGTH] = 0x0100,
            [HALTER_CFG_INVALID_ARGUMENT] = 0x0103,
            [HALTER_CFG_INVALID_STATE] = 0x0300,
            [HALTER_CFG_VERSION_MISMATCH] = 0x0401, /* ERR_BUSY */
            [HALTER_CFG_STORAGE_FAILED] = 0x0500,   /* ERR_INTERNAL */
        };
        size_t n = 0;
        halter_cfg_result_t r = config_command(NULL, opcode == 0x0031, p, plen, res,
                                               HALTER_CONFIG_RESULT_MAX, &n);
        *res_len = r == HALTER_CFG_OK ? (uint16_t)n : 0u;
        return k_res[r];
    }
    case 0x0021: { /* SET_TIME (schema: u64 s, u32 ns, quality, source) */
        if (plen != 14u) {
            return 0x0100;
        }
        uint64_t s = (uint64_t)halter_get_le32(p) | ((uint64_t)halter_get_le32(p + 4) << 32);
        uint32_t ns = halter_get_le32(p + 8);
        if (ns > 999999999u || s < 1600000000ull || s > 0xFFFFFFFFull) {
            return 0x0103;
        }
        g_time_offset_ms = (int64_t)(s * 1000u + ns / 1000000u) - k_uptime_get();
        g_time_valid = true;
        halter_lc_result_t r = halter_lc_time_restored(&g_lc, TEST_PERMS, (uint32_t)s, &o);
        LOG_INF("time set: %u (source %u)", (uint32_t)s, p[13]);
        return lc_result(r, &o);
    }
    default:
        return HALTER_RES_ERR_UNKNOWN_OPCODE;
    }
}

/* ---- USB export hooks ---- */

static void export_lock(void *c)
{
    ARG_UNUSED(c);
    k_mutex_lock(&g_storage_lock, K_FOREVER);
}

static void export_unlock(void *c)
{
    ARG_UNUSED(c);
    k_mutex_unlock(&g_storage_lock);
}

static bool export_acq_active(void *c)
{
    ARG_UNUSED(c);
    return g_acq_running || g_lc.state == HALTER_REC_RECORDING;
}

static uint32_t export_now(void *c)
{
    ARG_UNUSED(c);
    return now_s();
}

/* Called with the storage lock held. Verified export only: never reclamation. */
static void export_verified(void *c, uint32_t session, const uint8_t sha[32])
{
    ARG_UNUSED(c);
    halter_session_record_t keep = g_rec;
    load_rec(session);
    if (g_rec.session_id == session) {
        g_rec.export_state = HALTER_EXPORT_VERIFIED;
        save_rec_locked();
    }
    halter_lc_output_t o = {.event_count = 1, .event_code = {0x0702}, .event_data = {session}};
    write_events_locked(&o);
    LOG_INF("export of session %u verified, sha256 %02x%02x%02x%02x...", session, sha[0], sha[1],
            sha[2], sha[3]);
    if (keep.session_id != session) {
        g_rec = keep; /* current session record stays loaded */
    }
}

uint16_t halter_app_period_us(void)
{
    return (uint16_t)g_profile.period_us;
}

halter_export_server_t *halter_app_export_server(void)
{
    return g_ready && g_storage_ok ? &g_export : NULL;
}

/* ---- boot ---- */

static void log_profile(void)
{
    const halter_profile_t *p = &g_profile;
    LOG_INF("profile: config v%u, lead %u, %u ch, period %u us (R2 %u R3 %u), %u B/s", g_cfg.version,
            g_cfg.lead_mode, p->channels, p->period_us, p->afe.r2, p->afe.r3, p->data_rate_bps);
    LOG_INF("profile: %u frames/page = %u ms, staging %u frames (%u us stall, load %u permille)",
            p->frames_per_page, p->page_duration_ms, p->staging_frames, p->in.stall_us,
            p->write_load_permille);
    LOG_INF("profile: power-cut loss <= %u samples (%u ms); free capacity %u s (%u h)",
            p->power_cut_loss_frames, p->power_cut_loss_ms, p->capacity_s, p->capacity_s / 3600u);
}

static bool profile_for(const halter_config_t *c, halter_profile_t *out)
{
    halter_profile_in_t in;
    halter_config_profile_in(c, &g_base, &in);
    return c->period_ns != 0u && halter_profile_compute(&in, out) == HALTER_OK;
}

/* Stored configuration if valid, else the Kconfig defaults (logged, not written). */
static bool load_config(void)
{
    g_base = (halter_profile_in_t){.page_size = g_nand.geometry.page_size,
                                   .pages_per_block = g_nand.geometry.pages_per_block,
                                   .ecg_blocks = g_storage_ok ? halter_storage_ecg_blocks_free(&g_st) : 0u,
                                   .stall_us = CONFIG_HALTER_STORAGE_STALL_US};
    uint8_t b[HALTER_CONFIG_RECORD_SIZE];
    size_t len = 0;
    if (g_storage_ok &&
        g_st.kv.ops->read(g_st.kv.ctx, HALTER_KV_KEY_CONFIG, b, sizeof(b), &len) == HALTER_OK) {
        if (halter_config_decode(&g_cfg, b, len) == HALTER_OK && profile_for(&g_cfg, &g_profile)) {
            log_profile();
            return true;
        }
        LOG_ERR("stored configuration invalid: using build defaults");
    }
    uint64_t ns = 1000000000ull * CONFIG_HALTER_SAMPLE_RATE_DEN;
    g_cfg = (halter_config_t){.version = 0, .lead_mode = CONFIG_HALTER_LEAD_MODE,
                              .period_ns = (ns % CONFIG_HALTER_SAMPLE_RATE_NUM) == 0u
                                               ? (uint32_t)(ns / CONFIG_HALTER_SAMPLE_RATE_NUM)
                                               : 0u};
    if (!profile_for(&g_cfg, &g_profile)) {
        LOG_ERR("recording profile rejected: lead %u rate %u/%u stall %u us", g_cfg.lead_mode,
                CONFIG_HALTER_SAMPLE_RATE_NUM, CONFIG_HALTER_SAMPLE_RATE_DEN, g_base.stall_us);
        memset(&g_profile, 0, sizeof(g_profile));
        return false;
    }
    log_profile();
    return true;
}

static bool session_active(void)
{
    return g_acq_running || g_lc.state == HALTER_REC_RECORDING || g_lc.state == HALTER_REC_PAUSED ||
           g_lc.state == HALTER_REC_INTERRUPTED;
}

/* GET/SET_CONFIGURATION for BLE (0x0030/0x0031) and USB (0x10/0x11). */
static halter_cfg_result_t config_command(void *ctx, bool set, const uint8_t *req, size_t len,
                                          uint8_t *res, size_t cap, size_t *res_len)
{
    ARG_UNUSED(ctx);
    static const uint8_t all[2] = {0, 0};
    k_mutex_lock(&g_storage_lock, K_FOREVER);
    halter_cfg_result_t r;
    if (!set) {
        r = halter_config_get(&g_cfg, &g_profile, req, len, res, cap, res_len);
    } else {
        halter_config_t next;
        halter_profile_t np;
        r = halter_config_set(&g_cfg, &g_base, session_active(), req, len, &next, &np);
        if (r == HALTER_CFG_OK) {
            uint8_t b[HALTER_CONFIG_RECORD_SIZE];
            halter_config_encode(&next, b);
            if (g_st.kv.ops->write(g_st.kv.ctx, HALTER_KV_KEY_CONFIG, b, sizeof(b)) != HALTER_OK) {
                r = HALTER_CFG_STORAGE_FAILED; /* nothing applied */
            }
        }
        if (r == HALTER_CFG_OK) {
            g_cfg = next;
            g_profile = np;
            k_timer_start(&sample_timer, K_USEC(g_profile.period_us), K_USEC(g_profile.period_us));
            LOG_INF("configuration changed");
            log_profile();
            r = halter_config_get(&g_cfg, &g_profile, all, sizeof(all), res, cap, res_len);
        }
    }
    k_mutex_unlock(&g_storage_lock);
    return r;
}

int halter_app_start(void)
{
    halter_lc_init(&g_lc);
    if (halter_spi_nand_init(&g_nand) == 0 && halter_kv_nvs_init(&g_kv) == 0 &&
        halter_storage_init(&g_st, g_nand, g_kv) == HALTER_OK) {
        halter_storage_recovery_t rep;
        halter_status_t s = halter_storage_mount(&g_st, &rep);
        if (s == HALTER_ERR_ERASED) {
            LOG_WRN("NAND unformatted: formatting (engineering build)");
            s = halter_storage_format(&g_st);
        }
        g_storage_ok = s == HALTER_OK;
        LOG_INF("storage: %s, ECG cursor block %u page %u, %u ECG blocks free",
                g_storage_ok ? "mounted" : "FAILED", g_st.ecg_block, g_st.ecg_index,
                halter_storage_ecg_blocks_free(&g_st));
    }
    if (!load_config()) {
        g_storage_ok = false; /* no recording or export with an invalid profile */
    }
    if (g_storage_ok) {
        (void)halter_lc_deserialize(&g_lc, g_st.app_state);
    }
    g_lc.rx = k_test_rx; /* prescription store is OPEN: engineering test prescription */
    halter_lc_output_t o;
    halter_lc_checks_t chk = checks();
    halter_lc_on_boot(&g_lc, g_storage_ok, now_s(), &chk, &o);
    if (g_storage_ok) {
        load_rec(g_lc.session_id);
        if (g_rec.session_id != 0u && g_rec.first_page != 0xFFFFFFFFu &&
            (g_lc.state == HALTER_REC_INTERRUPTED || g_lc.state == HALTER_REC_PAUSED)) {
            /* Pages written before the reset belong to this session: extend its range. */
            uint32_t last = last_written_page();
            if (last > g_rec.last_page) {
                g_rec.last_page = last;
                save_rec_locked();
            }
        }
    }
    halter_lc_output_t o2 = {0};
    if (g_lc.state == HALTER_REC_IDLE || g_lc.state == HALTER_REC_FINALIZED) {
        (void)halter_lc_provision(&g_lc, TEST_PERMS, &k_test_rx, &o2);
    }
    if (g_storage_ok) {
        apply(&o);
        apply(&o2);
    }
    LOG_INF("lifecycle: state %d hold 0x%02x session %u segment %u (time %s)", g_lc.state,
            g_lc.hold, g_lc.session_id, g_lc.segment, g_time_valid ? "valid" : "INVALID: use SET_TIME");
    if (g_profile.period_us != 0u) {
        k_timer_start(&sample_timer, K_USEC(g_profile.period_us), K_USEC(g_profile.period_us));
    }
    k_work_schedule(&lc_tick_work, K_SECONDS(1));
    static const halter_export_hooks_t hooks = {
        .ctx = NULL, .lock = export_lock, .unlock = export_unlock,
        .acquisition_active = export_acq_active, .now = export_now,
        .export_verified = export_verified, .config = config_command};
    uint8_t fw[24] = {0, 1, 0, 0}; /* 0.1.0, engineering */
    g_device_uid = ((uint64_t)NRF_FICR->DEVICEID[1] << 32) | NRF_FICR->DEVICEID[0];
    if (g_storage_ok) {
        halter_export_server_init(&g_export, &g_st, &hooks, g_device_uid, fw);
    }
    g_ready = true;
    return g_storage_ok ? 0 : -EIO;
}

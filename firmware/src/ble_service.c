/*
 * HALTER BLE GATT service (WBS 7.1 engineering bring-up).
 *
 * UUIDs, characteristics and framing per BLE ICD v0.3 draft. All HALTER
 * characteristics require an encrypted link (standard BLE pairing; production
 * pairing/authorization design is OPEN). Commands handled: GET_CAPABILITIES,
 * GET_STATUS, SUBSCRIBE_LIVE, UNSUBSCRIBE_LIVE.
 *
 * Live data comes from an ENGINEERING TEST SIGNAL (1 mV, about 1 Hz sine at
 * 266.67 SPS), not from the ADS1293, until the AFE hardware is reworked (HB-12).
 * Frames that cannot be sent are dropped and the next frame carries the gap flag.
 */
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "halter/afe/ads1293.h"
#include "halter/ble/ble_proto.h"
#include "halter/util/raw24.h"

LOG_MODULE_REGISTER(halter_ble, LOG_LEVEL_INF);

#define HALTER_UUID(n) BT_UUID_128_ENCODE(0x6f3a0000 + (n), 0x8d7b, 0x4c21, 0xa5e2, 0x3b7f00000000)
static const struct bt_uuid_128 uuid_svc = BT_UUID_INIT_128(HALTER_UUID(1));
static const struct bt_uuid_128 uuid_cmd = BT_UUID_INIT_128(HALTER_UUID(2));
static const struct bt_uuid_128 uuid_res = BT_UUID_INIT_128(HALTER_UUID(3));
static const struct bt_uuid_128 uuid_live = BT_UUID_INIT_128(HALTER_UUID(4));
static const struct bt_uuid_128 uuid_status = BT_UUID_INIT_128(HALTER_UUID(5));
static const struct bt_uuid_128 uuid_event = BT_UUID_INIT_128(HALTER_UUID(6));
static const struct bt_uuid_128 uuid_caps = BT_UUID_INIT_128(HALTER_UUID(7));

#define PERM_R BT_GATT_PERM_READ_ENCRYPT
#define PERM_W BT_GATT_PERM_WRITE_ENCRYPT
#define CCC_PERM (BT_GATT_PERM_READ | BT_GATT_PERM_WRITE_ENCRYPT)

#define PERIOD_US 3750u /* D-9 */
#define LIVE_BUF 244u

static struct bt_conn *g_conn;
static uint8_t g_caps[HALTER_BLE_CAPS_SIZE];
static uint8_t g_status[HALTER_BLE_STATUS_SIZE];
static uint32_t g_status_seq;

/* Live stream state. */
static bool g_streaming;
static uint32_t g_stream_id;
static uint32_t g_packet_seq;
static uint8_t g_frames_per_packet;
static uint64_t g_sample_index; /* frames generated since boot */
static bool g_gap_pending;
static uint32_t g_dropped;

K_MSGQ_DEFINE(live_q, LIVE_BUF + 2u, 4, 4); /* [len lo, len hi, frame...] */

/* ---- test signal ---- */

static const int16_t k_sine64[64] = {
    0,     1138,  2266,  3375,  4455,  5496,  6489,  7426,  8297,  9096,  9815,
    10446, 10984, 11423, 11760, 11991, 12116, 12133, 12042, 11846, 11546, 11146,
    10650, 10063, 9392,  8644,  7826,  6948,  6020,  5051,  4052,  3034,  2007,
    984,   -26,   -1030, -2024, -3001, -3954, -4874, -5754, -6586, -7364, -8079,
    -8726, -9298, -9790, -10197, -10514, -10739, -10869, -10903, -10841, -10684,
    -10432, -10088, -9656, -9137, -8536, -7858, -7106, -6286, -5404, -4466};

static int32_t test_signal_raw(uint64_t n)
{
    /* About 1 Hz: 64 table steps per 266.67 samples. */
    return k_sine64[(uint32_t)((n * 64u * 3u) / 800u) % 64u];
}

/* ---- GATT ---- */

static ssize_t read_caps(struct bt_conn *c, const struct bt_gatt_attr *a, void *buf, uint16_t len,
                         uint16_t off)
{
    return bt_gatt_attr_read(c, a, buf, len, off, g_caps, sizeof(g_caps));
}

static void refresh_status(void)
{
    halter_ble_status_t s = {0};
    s.status_sequence = ++g_status_seq;
    s.device_state = 1;    /* READY */
    s.recording_state = 0; /* IDLE: no recording in this build */
    s.lead_mode = 1;
    s.channel_count = 1;
    s.battery_percent = 255;
    s.storage_percent_remaining = 255;
    s.time_quality = 0;
    s.live_stream_state = g_streaming ? 1 : 0;
    s.current_sample_index = g_sample_index;
    s.estimated_remaining_seconds = 0xFFFFFFFFu;
    (void)halter_ble_encode_status(&s, g_status);
}

static ssize_t read_status(struct bt_conn *c, const struct bt_gatt_attr *a, void *buf,
                           uint16_t len, uint16_t off)
{
    refresh_status();
    return bt_gatt_attr_read(c, a, buf, len, off, g_status, sizeof(g_status));
}

static ssize_t write_cmd(struct bt_conn *c, const struct bt_gatt_attr *a, const void *buf,
                         uint16_t len, uint16_t off, uint8_t flags);

BT_GATT_SERVICE_DEFINE(halter_svc,
    BT_GATT_PRIMARY_SERVICE(&uuid_svc),
    BT_GATT_CHARACTERISTIC(&uuid_cmd.uuid, BT_GATT_CHRC_WRITE, PERM_W, NULL, write_cmd, NULL),
    BT_GATT_CHARACTERISTIC(&uuid_res.uuid, BT_GATT_CHRC_INDICATE, 0, NULL, NULL, NULL),
    BT_GATT_CCC(NULL, CCC_PERM),
    BT_GATT_CHARACTERISTIC(&uuid_live.uuid, BT_GATT_CHRC_NOTIFY, 0, NULL, NULL, NULL),
    BT_GATT_CCC(NULL, CCC_PERM),
    BT_GATT_CHARACTERISTIC(&uuid_status.uuid, BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY, PERM_R,
                           read_status, NULL, NULL),
    BT_GATT_CCC(NULL, CCC_PERM),
    BT_GATT_CHARACTERISTIC(&uuid_event.uuid, BT_GATT_CHRC_NOTIFY, 0, NULL, NULL, NULL),
    BT_GATT_CCC(NULL, CCC_PERM),
    BT_GATT_CHARACTERISTIC(&uuid_caps.uuid, BT_GATT_CHRC_READ, PERM_R, read_caps, NULL, NULL),
);

/* Attribute indexes in halter_svc.attrs (value attributes). */
#define ATTR_RES 4
#define ATTR_LIVE 7
#define ATTR_STATUS 10

static struct bt_gatt_indicate_params g_ind;
static uint8_t g_ind_buf[HALTER_BLE_RES_HDR_SIZE + HALTER_BLE_STATUS_SIZE];
static atomic_t g_ind_busy;

static void ind_done(struct bt_conn *c, struct bt_gatt_indicate_params *p, uint8_t err)
{
    ARG_UNUSED(c);
    ARG_UNUSED(p);
    ARG_UNUSED(err);
    atomic_clear(&g_ind_busy);
}

static void send_result(const halter_ble_cmd_hdr_t *req, uint16_t result, const uint8_t *payload,
                        uint16_t plen)
{
    size_t len = 0;
    if (g_conn == NULL || !atomic_cas(&g_ind_busy, 0, 1)) {
        LOG_WRN("result for opcode 0x%04x not sent (busy or no link)", req->opcode);
        return;
    }
    if (halter_ble_encode_result(req, result, payload, plen, g_ind_buf, sizeof(g_ind_buf), &len) !=
        HALTER_OK) {
        atomic_clear(&g_ind_busy);
        return;
    }
    g_ind.attr = &halter_svc.attrs[ATTR_RES];
    g_ind.func = ind_done;
    g_ind.data = g_ind_buf;
    g_ind.len = (uint16_t)len;
    if (bt_gatt_indicate(g_conn, &g_ind) != 0) {
        atomic_clear(&g_ind_busy);
    }
}

static ssize_t write_cmd(struct bt_conn *c, const struct bt_gatt_attr *a, const void *buf,
                         uint16_t len, uint16_t off, uint8_t flags)
{
    ARG_UNUSED(a);
    ARG_UNUSED(flags);
    if (off != 0u) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }
    halter_ble_cmd_hdr_t h = {0};
    const uint8_t *p = NULL;
    halter_status_t s = halter_ble_parse_command(buf, len, &h, &p);
    if (s != HALTER_OK) {
        if (len >= HALTER_BLE_CMD_HDR_SIZE) {
            /* Well-formed enough to answer: say why. */
            send_result(&h, s == HALTER_ERR_UNSUPPORTED ? HALTER_RES_ERR_UNSUPPORTED_VERSION
                                                        : HALTER_RES_ERR_INVALID_LENGTH,
                        NULL, 0);
        }
        return len;
    }
    switch (h.opcode) {
    case HALTER_OP_GET_CAPABILITIES:
        send_result(&h, HALTER_RES_OK, g_caps, sizeof(g_caps));
        break;
    case HALTER_OP_GET_STATUS:
        refresh_status();
        if (bt_gatt_get_mtu(c) < HALTER_BLE_ATT_OVERHEAD + HALTER_BLE_RES_HDR_SIZE + HALTER_BLE_STATUS_SIZE) {
            send_result(&h, HALTER_RES_ERR_MTU_TOO_SMALL, NULL, 0); /* read the characteristic instead */
        } else {
            send_result(&h, HALTER_RES_OK, g_status, sizeof(g_status));
        }
        break;
    case HALTER_OP_SUBSCRIBE_LIVE: {
        if (h.payload_length != 4u || p[0] != 0x01u || p[2] != 0u || p[3] != 0u) {
            send_result(&h, HALTER_RES_ERR_INVALID_ARGUMENT, NULL, 0);
            break;
        }
        uint8_t frames = halter_ble_live_frames_for_mtu(bt_gatt_get_mtu(c), 1);
        if (frames == 0u) {
            send_result(&h, HALTER_RES_ERR_MTU_TOO_SMALL, NULL, 0);
            break;
        }
        if (p[1] != 0u && p[1] < frames) {
            frames = p[1];
        }
        g_frames_per_packet = frames;
        g_stream_id++;
        g_packet_seq = 0;
        g_gap_pending = false;
        uint8_t res[HALTER_BLE_SUBSCRIBE_RES_SIZE];
        (void)halter_ble_encode_subscribe_result(g_stream_id, frames, 1, g_sample_index, res);
        g_streaming = true;
        send_result(&h, HALTER_RES_OK, res, sizeof(res));
        LOG_INF("live stream %u: %u frames/notification (MTU %u)", g_stream_id, frames,
                bt_gatt_get_mtu(c));
        break;
    }
    case HALTER_OP_UNSUBSCRIBE_LIVE:
        g_streaming = false;
        send_result(&h, HALTER_RES_OK, NULL, 0);
        break;
    default:
        send_result(&h, HALTER_RES_ERR_UNKNOWN_OPCODE, NULL, 0);
        break;
    }
    return len;
}

/* ---- live generation (timer) and sending (thread) ---- */

static uint8_t g_batch[HALTER_BLE_MAX_BATCH * 3u];
static uint8_t g_batch_n;
static uint64_t g_batch_first;

static void sample_tick(struct k_timer *t)
{
    ARG_UNUSED(t);
    uint64_t n = g_sample_index++;
    if (!g_streaming || g_conn == NULL) {
        g_batch_n = 0;
        return;
    }
    if (g_batch_n == 0u) {
        g_batch_first = n;
    }
    (void)halter_raw24_encode(test_signal_raw(n), &g_batch[3u * g_batch_n]);
    if (++g_batch_n < g_frames_per_packet) {
        return;
    }
    uint8_t msg[LIVE_BUF + 2u];
    size_t len = 0;
    halter_ble_live_hdr_t h = {.flags = g_gap_pending ? 1u : 0u, .stream_id = g_stream_id,
                               .packet_sequence = g_packet_seq, .first_sample_index = g_batch_first,
                               .sample_count = g_batch_n, .channel_count = 1};
    g_batch_n = 0;
    if (halter_ble_encode_live(&h, g_batch, msg + 2, LIVE_BUF, &len) != HALTER_OK) {
        return;
    }
    msg[0] = (uint8_t)len;
    msg[1] = (uint8_t)(len >> 8);
    if (k_msgq_put(&live_q, msg, K_NO_WAIT) == 0) {
        g_packet_seq++;
        g_gap_pending = false;
    } else {
        g_dropped++;
        g_gap_pending = true; /* next frame tells the app samples are missing */
    }
}

K_TIMER_DEFINE(sample_timer, sample_tick, NULL);

static void live_sender(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    uint8_t msg[LIVE_BUF + 2u];
    for (;;) {
        k_msgq_get(&live_q, msg, K_FOREVER);
        uint16_t len = (uint16_t)(msg[0] | (msg[1] << 8));
        if (g_conn != NULL && bt_gatt_notify(g_conn, &halter_svc.attrs[ATTR_LIVE], msg + 2, len) != 0) {
            g_dropped++; /* the following frame's gap flag is set by the producer side */
            g_gap_pending = true;
        }
    }
}

K_THREAD_DEFINE(live_tx, 2048, live_sender, NULL, NULL, NULL, 5, 0, 0);

/* ---- connection and advertising ---- */

static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA_BYTES(BT_DATA_UUID128_ALL, HALTER_UUID(1)),
};
static const struct bt_data sd[] = {
    BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME, sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static void adv_restart(struct k_work *w)
{
    ARG_UNUSED(w);
    int err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));
    if (err != 0 && err != -EALREADY) {
        LOG_ERR("advertising failed: %d", err);
    }
}
static K_WORK_DEFINE(adv_work, adv_restart);

static void connected(struct bt_conn *c, uint8_t err)
{
    if (err != 0u) {
        return;
    }
    g_conn = bt_conn_ref(c);
    LOG_INF("connected");
}

static void disconnected(struct bt_conn *c, uint8_t reason)
{
    ARG_UNUSED(c);
    /* Live stream stops; local recording (when present) is unaffected. */
    g_streaming = false;
    if (g_conn != NULL) {
        bt_conn_unref(g_conn);
        g_conn = NULL;
    }
    LOG_INF("disconnected (0x%02x), %u live frames dropped", reason, g_dropped);
    k_work_submit(&adv_work);
}

static void security_changed(struct bt_conn *c, bt_security_t level, enum bt_security_err err)
{
    ARG_UNUSED(c);
    LOG_INF("security level %d, err %d", level, err);
}

BT_CONN_CB_DEFINE(conn_cb) = {
    .connected = connected,
    .disconnected = disconnected,
    .security_changed = security_changed,
};

int halter_ble_start(void)
{
    halter_ble_caps_t caps = {.feature_flags = 0, .max_command_size = 512,
                              .minimum_live_att_mtu = HALTER_BLE_MIN_LIVE_MTU,
                              .sample_period_us = PERIOD_US, .max_channel_count = 1,
                              .supported_lead_modes_mask = 0x02, .sample_format = 1,
                              .max_batch_sample_frames = HALTER_BLE_MAX_BATCH};
    (void)halter_ble_encode_caps(&caps, g_caps);
    int err = bt_enable(NULL);
    if (err != 0) {
        LOG_ERR("bt_enable: %d", err);
        return err;
    }
    k_timer_start(&sample_timer, K_USEC(PERIOD_US), K_USEC(PERIOD_US));
    k_work_submit(&adv_work);
    LOG_INF("BLE advertising as \"%s\" (engineering test signal on live stream)",
            CONFIG_BT_DEVICE_NAME);
    return 0;
}

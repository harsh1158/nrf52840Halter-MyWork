/* USB export server end to end on the simulators, through the real frame codec and
 * stream parser on both sides (64-byte pieces): list, export, interrupt, resume,
 * finalize, and the refusal rules. */
#include <stdio.h>
#include <string.h>

#include "test_harness.h"

#include "halter/acq/acquisition.h"
#include "halter/sim/kv_sim.h"
#include "halter/sim/nand_sim.h"
#include "halter/storage/storage.h"
#include "halter/usb/export_server.h"
#include "halter/util/crc32.h"
#include "halter/util/le.h"
#include "halter/util/sha256.h"

#define ADCMAX 0xF30000u

static halter_nand_sim_t *g_nand;
static halter_kv_sim_t *g_kv;
static halter_storage_t g_st;
static halter_acq_t g_acq;
static halter_export_server_t g_srv;
static bool g_recording;
static int g_verified_calls;
static uint32_t g_verified_session;
static halter_usb_rx_t g_dev_rx, g_host_rx;
static uint8_t g_resp[HALTER_USB_MAX_FRAME];
static uint8_t g_file[400000]; /* host's received archive */
static uint32_t g_seq;

static void hk_lock(void *c) { (void)c; }
static void hk_unlock(void *c) { (void)c; }
static bool hk_active(void *c) { (void)c; return g_recording; }
static uint32_t hk_now(void *c) { (void)c; return 1800000000u; }
static void hk_verified(void *c, uint32_t session, const uint8_t sha[32])
{
    (void)c;
    (void)sha;
    g_verified_calls++;
    g_verified_session = session;
}

/* Record a session through the pipeline and write its session record. */
static void record(uint32_t session, uint32_t n, uint8_t slot)
{
    halter_acq_config_t c = {.page_size = 4096, .staging_frames = HALTER_ACQ_STAGING_FRAMES, .session_id = session, .period_ns = 3750000u,
                             .adcmax = ADCMAX, .start_epoch_ms = 1800000000000ull + session * 100000000ull};
    CHECK_EQ(halter_acq_init(&g_acq, &c), HALTER_OK);
    uint32_t first = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {
        CHECK_EQ(halter_acq_on_sample(&g_acq, ADCMAX / 2u + i, i + 1u), HALTER_OK);
        if (i + 1u == n) {
            CHECK_EQ(halter_acq_flush(&g_acq), HALTER_OK);
        }
        halter_acq_page_t *p = halter_acq_pending_page(&g_acq);
        if (p != NULL) {
            halter_page_header_t h = p->hdr;
            CHECK_EQ(halter_storage_write(&g_st, &h, p->samples, p->frames * 3u, p->events, false), HALTER_OK);
            halter_acq_page_done(&g_acq);
            first = first == 0xFFFFFFFFu ? g_st.last_page : first;
        }
    }
    halter_session_record_t r = {.session_id = session, .start_epoch = 1800000000u + session * 100000u,
                                 .end_epoch = 1800000000u + session * 100000u + 30u,
                                 .first_page = first, .last_page = g_st.last_page, .frames = n,
                                 .lead_mode = 1};
    uint8_t b[HALTER_SESSION_RECORD_SIZE];
    halter_session_record_encode(&r, b);
    CHECK_EQ(g_st.kv.ops->write(g_st.kv.ctx, (uint16_t)(HALTER_KV_KEY_SESSION_BASE + slot), b, sizeof(b)), HALTER_OK);
}

/* Send one request: encode, deliver to the device parser in 64-byte pieces, handle,
 * deliver the response to the host parser in 64-byte pieces. */
static halter_status_t transact(uint8_t type, uint64_t tid, const uint8_t *payload, uint32_t plen,
                                halter_usb_hdr_t *rh, const uint8_t **rp)
{
    static uint8_t req[2048];
    size_t len = 0;
    halter_usb_hdr_t h = {.major = 1, .frame_type = type, .transfer_id = tid, .sequence = ++g_seq,
                          .payload_length = plen};
    CHECK_EQ(halter_usb_encode_frame(&h, payload, req, sizeof(req), &len), HALTER_OK);
    size_t resp_len = 0;
    for (size_t off = 0; off < len && resp_len == 0u;) {
        size_t n = len - off < 64u ? len - off : 64u, pos = 0;
        while (pos < n) {
            size_t used = 0;
            halter_usb_hdr_t dh;
            const uint8_t *dp = NULL;
            uint16_t err = 0;
            halter_status_t s = halter_usb_rx_feed(&g_dev_rx, req + off + pos, n - pos, &used, &dh, &dp, &err);
            pos += used;
            if (s == HALTER_ERR_FORMAT) {
                continue; /* framing error: device sends an ERROR frame and keeps reading */
            }
            if (s == HALTER_OK) {
                CHECK_EQ(halter_export_handle(&g_srv, &dh, dp, 0u, g_resp, sizeof(g_resp), &resp_len),
                         HALTER_OK);
                break;
            }
            if (s != HALTER_ERR_LENGTH) {
                break;
            }
        }
        off += n;
    }
    for (size_t off = 0; off < resp_len;) {
        size_t n = resp_len - off < 64u ? resp_len - off : 64u, used = 0;
        uint16_t err = 0;
        halter_status_t s = halter_usb_rx_feed(&g_host_rx, g_resp + off, n, &used, rh, rp, &err);
        off += used;
        if (s == HALTER_OK) {
            return HALTER_OK;
        }
        if (s == HALTER_ERR_FORMAT) {
            return s;
        }
    }
    return HALTER_ERR_LENGTH;
}

static uint8_t begin_req[48];

static void begin_payload(uint32_t session, const uint8_t *archive_id, uint64_t tid, uint32_t hv, bool resume)
{
    memset(begin_req, 0, sizeof(begin_req));
    halter_put_le32(begin_req, session);
    if (archive_id != NULL) {
        memcpy(begin_req + 16, archive_id, 16);
    }
    halter_put_le32(begin_req + 32, (uint32_t)tid);
    halter_put_le32(begin_req + 36, (uint32_t)(tid >> 32));
    halter_put_le32(begin_req + 40, hv);
    begin_req[44] = 1;
    halter_put_le16(begin_req + 46, resume ? 1u : 0u);
}

/* Read chunk i, check its CRC, store it in the host file, ack it. */
static void fetch_and_ack(uint64_t tid, uint32_t i)
{
    uint8_t rq[16] = {0};
    halter_usb_hdr_t rh;
    const uint8_t *rp = NULL;
    halter_put_le32(rq, i);
    halter_put_le32(rq + 8, i * 4096u);
    CHECK_EQ(transact(HALTER_USB_READ_EXPORT_CHUNK, tid, rq, 16, &rh, &rp), HALTER_OK);
    CHECK(rh.frame_type == HALTER_USB_EXPORT_DATA && rh.status == 0);
    uint16_t dlen = halter_get_le16(rp + 12);
    CHECK_EQ(halter_get_le32(rp), i);
    CHECK_EQ(halter_get_le32(rp + 14), halter_crc32(rp + 18, dlen));
    memcpy(g_file + (size_t)i * 4096u, rp + 18, dlen);
    CHECK_EQ(transact(HALTER_USB_ACK_VERIFIED_CHUNK, tid, rq, 16, &rh, &rp), HALTER_OK);
    CHECK_EQ(halter_get_le32(rp), i);
}

static void test_session_record_period(void)
{
    halter_session_record_t r = {.session_id = 9, .first_page = 1, .last_page = 2,
                                 .lead_mode = 1, .period_us = 2500}, d;
    uint8_t b[HALTER_SESSION_RECORD_SIZE];
    halter_session_record_encode(&r, b);
    CHECK_EQ(b[30], 0xC4);
    CHECK_EQ(b[31], 0x09);
    CHECK_EQ(halter_session_record_decode(&d, b), HALTER_OK);
    CHECK_EQ(d.period_us, 2500);
    b[30] = 0;
    b[31] = 0; /* record written before the profile existed */
    CHECK_EQ(halter_session_record_decode(&d, b), HALTER_OK);
    CHECK_EQ(d.period_us, 3750);
}

static halter_config_t g_cfg = {.version = 1, .lead_mode = 1, .period_ns = 3750000};
static bool g_cfg_persist_fails;

static halter_cfg_result_t hk_config(void *ctx, bool set, const uint8_t *req, size_t len,
                                     uint8_t *res, size_t cap, size_t *res_len)
{
    (void)ctx;
    const halter_profile_in_t base = {.page_size = 4096, .pages_per_block = 64, .ecg_blocks = 10,
                                      .stall_us = 30000};
    halter_profile_in_t in;
    halter_profile_t p;
    if (set) {
        halter_config_t next;
        halter_cfg_result_t r = halter_config_set(&g_cfg, &base, g_recording, req, len, &next, &p);
        if (r != HALTER_CFG_OK) {
            return r;
        }
        if (g_cfg_persist_fails) {
            return HALTER_CFG_STORAGE_FAILED;
        }
        g_cfg = next;
        static const uint8_t all[2] = {0, 0};
        return halter_config_get(&g_cfg, &p, all, 2, res, cap, res_len);
    }
    halter_config_profile_in(&g_cfg, &base, &in);
    (void)halter_profile_compute(&in, &p);
    return halter_config_get(&g_cfg, &p, req, len, res, cap, res_len);
}

static void test_usb_configuration(void)
{
    halter_usb_hdr_t rh;
    const uint8_t *rp = NULL;
    uint8_t fw[24] = {0};
    halter_export_hooks_t hk = {NULL, hk_lock, hk_unlock, hk_active, hk_now, hk_verified, NULL};
    halter_export_server_init(&g_srv, NULL, &hk, 1, fw);
    halter_usb_rx_init(&g_dev_rx, HALTER_USB_MAX_CONTROL_PAYLOAD);
    halter_usb_rx_init(&g_host_rx, HALTER_USB_MAX_PAYLOAD);
    uint8_t all[2] = {0, 0};
    CHECK_EQ(transact(HALTER_USB_GET_CONFIGURATION, 0, all, 2, &rh, &rp), HALTER_OK);
    CHECK(rh.frame_type == HALTER_USB_ERROR && rh.status == HALTER_USB_ERR_UNKNOWN_FRAME_TYPE);

    hk.config = hk_config;
    halter_export_server_init(&g_srv, NULL, &hk, 1, fw);
    CHECK_EQ(transact(HALTER_USB_GET_CONFIGURATION, 0, all, 2, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.frame_type, 0x90);
    CHECK_EQ(rh.status, HALTER_USB_OK);
    CHECK_EQ(rh.payload_length, 33);
    CHECK_EQ(halter_get_le32(rp + 15), 3750000u);

    /* SET period 2,500,000 ns (400 SPS), expected version 1. */
    uint8_t set[15] = {1, 0, 0, 0, 1, 0, 0, 0, 0x02, 0x00, 4, 0xA0, 0x25, 0x26, 0x00};
    g_recording = true;
    CHECK_EQ(transact(HALTER_USB_SET_CONFIGURATION, 0, set, 15, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_ACQUISITION_ACTIVE);
    g_recording = false;
    g_cfg_persist_fails = true;
    CHECK_EQ(transact(HALTER_USB_SET_CONFIGURATION, 0, set, 15, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_INTERNAL);
    CHECK_EQ(g_cfg.period_ns, 3750000u); /* nothing applied */
    g_cfg_persist_fails = false;
    CHECK_EQ(transact(HALTER_USB_SET_CONFIGURATION, 0, set, 15, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_OK);
    CHECK_EQ(halter_get_le32(rp), 2u);              /* config_version */
    CHECK_EQ(halter_get_le32(rp + 15), 2500000u);   /* period */
    CHECK_EQ(halter_get_le32(rp + 22), 0x800000u);  /* ADCMAX follows the rate */
    CHECK_EQ(transact(HALTER_USB_SET_CONFIGURATION, 0, set, 15, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_BUSY);       /* stale expected version */
    set[0] = 2;
    set[11] = 0x00; /* 4,000,000 ns = 0x003D0900: 250 SPS, not exact */
    set[12] = 0x09;
    set[13] = 0x3D;
    CHECK_EQ(transact(HALTER_USB_SET_CONFIGURATION, 0, set, 15, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_INVALID_ARGUMENT);
    CHECK_EQ(transact(HALTER_USB_SET_CONFIGURATION, 0, set, 7, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_BAD_LENGTH);
}

static void test_export_flow(void)
{
    const halter_nand_geometry_t g = {.page_size = 4096, .spare_size = 256, .pages_per_block = 16,
                                      .block_count = 64, .min_good_blocks = 60};
    g_nand = halter_nand_sim_create(&g, 4);
    g_kv = halter_kv_sim_create();
    CHECK_EQ(halter_storage_init(&g_st, halter_nand_sim_device(g_nand), halter_kv_sim_store(g_kv)), HALTER_OK);
    CHECK_EQ(halter_storage_format(&g_st), HALTER_OK);
    record(3, 5000, 0);
    record(4, 1500, 1);
    halter_export_hooks_t hk = {NULL, hk_lock, hk_unlock, hk_active, hk_now, hk_verified, NULL};
    uint8_t fw[24] = {0, 1, 0};
    halter_export_server_init(&g_srv, &g_st, &hk, 0xABCDEF0123456789ull, fw);
    halter_usb_rx_init(&g_dev_rx, HALTER_USB_MAX_CONTROL_PAYLOAD);
    halter_usb_rx_init(&g_host_rx, HALTER_USB_MAX_PAYLOAD);

    halter_usb_hdr_t rh;
    const uint8_t *rp = NULL;
    uint8_t hello[8] = {1, 0, 0, 0};
    CHECK_EQ(transact(HALTER_USB_HELLO, 0, hello, 8, &rh, &rp), HALTER_OK);
    CHECK(rh.frame_type == 0x81 && rh.status == 0 && halter_get_le16(rp + 10) == 4096);

    uint8_t list[8] = {0, 0, 0, 0, 15, 0, 0, 0};
    CHECK_EQ(transact(HALTER_USB_LIST_RECORDINGS, 0, list, 8, &rh, &rp), HALTER_OK);
    CHECK_EQ(halter_get_le16(rp + 4), 2);
    CHECK(halter_get_le32(rp + 8) == 3 && halter_get_le32(rp + 72) == 4);

    /* Refusals: recording active; unknown session; reclamation; unknown frame type. */
    g_recording = true;
    begin_payload(3, NULL, 0, 0xFFFFFFFFu, false);
    CHECK_EQ(transact(HALTER_USB_BEGIN_EXPORT, 0, begin_req, 48, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_ACQUISITION_ACTIVE);
    g_recording = false;
    begin_payload(99, NULL, 0, 0xFFFFFFFFu, false);
    CHECK_EQ(transact(HALTER_USB_BEGIN_EXPORT, 0, begin_req, 48, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_UNKNOWN_ARCHIVE);
    CHECK_EQ(transact(HALTER_USB_AUTHORIZE_RECLAMATION, 0, NULL, 0, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_RECLAMATION_DISABLED);
    CHECK_EQ(transact(0x55, 0, NULL, 0, &rh, &rp), HALTER_OK);
    CHECK(rh.frame_type == HALTER_USB_ERROR && rh.status == HALTER_USB_ERR_UNKNOWN_FRAME_TYPE);

    /* Begin export of session 3. */
    begin_payload(3, NULL, 0, 0xFFFFFFFFu, false);
    CHECK_EQ(transact(HALTER_USB_BEGIN_EXPORT, 0, begin_req, 48, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, 0);
    uint8_t archive_id[16], sha[32];
    memcpy(archive_id, rp, 16);
    uint64_t tid = (uint64_t)halter_get_le32(rp + 16) | ((uint64_t)halter_get_le32(rp + 20) << 32);
    uint64_t total = (uint64_t)halter_get_le32(rp + 24);
    uint32_t chunks = halter_get_le32(rp + 36);
    memcpy(sha, rp + 48, 32);
    CHECK(chunks >= 4 && halter_get_le32(rp + 40) == 0);
    printf("  export: %llu bytes, %u chunks\n", (unsigned long long)total, chunks);

    /* Wrong transfer id and bad offset are refused. */
    uint8_t rq[16] = {0};
    CHECK_EQ(transact(HALTER_USB_READ_EXPORT_CHUNK, tid + 1u, rq, 16, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_TRANSFER_MISMATCH);
    halter_put_le32(rq, 1);
    halter_put_le32(rq + 8, 100);
    CHECK_EQ(transact(HALTER_USB_READ_EXPORT_CHUNK, tid, rq, 16, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_INVALID_OFFSET);

    /* First two chunks, then the "cable is pulled": new parsers, resume from chunk 2. */
    fetch_and_ack(tid, 0);
    fetch_and_ack(tid, 1);
    halter_usb_rx_init(&g_dev_rx, HALTER_USB_MAX_CONTROL_PAYLOAD);
    halter_usb_rx_init(&g_host_rx, HALTER_USB_MAX_PAYLOAD);
    halter_export_server_init(&g_srv, &g_st, &hk, 0xABCDEF0123456789ull, fw); /* device reboot */
    begin_payload(3, archive_id, tid, 1, true);
    CHECK_EQ(transact(HALTER_USB_BEGIN_EXPORT, 0, begin_req, 48, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, 0);
    CHECK_EQ(halter_get_le32(rp + 40), 2); /* next chunk */
    CHECK(memcmp(rp, archive_id, 16) == 0 && memcmp(rp + 48, sha, 32) == 0);

    /* Finalize before all chunks are acknowledged is refused. */
    uint8_t fin[56];
    memcpy(fin, archive_id, 16);
    memset(fin + 16, 0, 32);
    halter_put_le32(fin + 48, (uint32_t)total);
    halter_put_le32(fin + 52, 0);
    CHECK_EQ(transact(HALTER_USB_FINALIZE_EXPORT, tid, fin, 56, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_INVALID_OFFSET);

    for (uint32_t i = 2; i < chunks; i++) {
        fetch_and_ack(tid, i);
    }
    /* Host computes SHA-256 over its file. Wrong digest first: no verification. */
    uint8_t mine[32];
    halter_sha256_t c;
    halter_sha256_init(&c);
    halter_sha256_update(&c, g_file, (size_t)total);
    halter_sha256_final(&c, mine);
    CHECK(memcmp(mine, sha, 32) == 0);
    fin[16] ^= 1;
    CHECK_EQ(transact(HALTER_USB_FINALIZE_EXPORT, tid, fin, 56, &rh, &rp), HALTER_OK);
    CHECK(rh.status == 0 && rp[0] == 0);
    CHECK_EQ(g_verified_calls, 0);
    memcpy(fin + 16, mine, 32);
    CHECK_EQ(transact(HALTER_USB_FINALIZE_EXPORT, tid, fin, 56, &rh, &rp), HALTER_OK);
    CHECK(rh.status == 0 && rp[0] == 1);
    CHECK(g_verified_calls == 1 && g_verified_session == 3);

    /* Source changed (more data appended to session 3's range): resume refused. */
    record(3, 3000, 0);
    begin_payload(3, archive_id, tid, chunks - 1u, true);
    CHECK_EQ(transact(HALTER_USB_BEGIN_EXPORT, 0, begin_req, 48, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, HALTER_USB_ERR_ARCHIVE_CHANGED);

    /* Garbage on the wire produces an ERROR frame and does not break the next request. */
    uint8_t junk[40];
    memset(junk, 0x5A, sizeof(junk));
    size_t used = 0, rl = 0;
    halter_usb_hdr_t dh;
    const uint8_t *dp = NULL;
    uint16_t err = 0;
    CHECK_EQ(halter_usb_rx_feed(&g_dev_rx, junk, sizeof(junk), &used, &dh, &dp, &err), HALTER_ERR_FORMAT);
    CHECK_EQ(g_dev_rx.have, 0); /* the whole garbage burst went in one error */
    CHECK_EQ(halter_export_handle(&g_srv, NULL, NULL, err, g_resp, sizeof(g_resp), &rl), HALTER_OK);
    CHECK_EQ(g_resp[6], HALTER_USB_ERROR);
    CHECK_EQ(transact(HALTER_USB_HELLO, 0, hello, 8, &rh, &rp), HALTER_OK);
    CHECK_EQ(rh.status, 0);

    CHECK_EQ(halter_nand_sim_stats(g_nand).programs > 0, 1);
    halter_kv_sim_destroy(g_kv);
    halter_nand_sim_destroy(g_nand);
}

int main(void)
{
    RUN(test_session_record_period);
    RUN(test_export_flow);
    RUN(test_usb_configuration);
    return TEST_RESULT();
}

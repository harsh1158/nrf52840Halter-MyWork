#include "halter/usb/export_server.h"

#include <string.h>

#include "halter/util/crc32.h"
#include "halter/util/le.h"
#include "halter/util/sha256.h"

static void put_le64(uint8_t *p, uint64_t v)
{
    halter_put_le32(p, (uint32_t)v);
    halter_put_le32(p + 4, (uint32_t)(v >> 32));
}

static uint64_t get_le64(const uint8_t *p)
{
    return (uint64_t)halter_get_le32(p) | ((uint64_t)halter_get_le32(p + 4) << 32);
}

void halter_session_record_encode(const halter_session_record_t *r,
                                  uint8_t out[HALTER_SESSION_RECORD_SIZE])
{
    memset(out, 0, HALTER_SESSION_RECORD_SIZE);
    halter_put_le32(out, r->session_id);
    halter_put_le32(out + 4, r->start_epoch);
    halter_put_le32(out + 8, r->end_epoch);
    halter_put_le32(out + 12, r->first_page);
    halter_put_le32(out + 16, r->last_page);
    halter_put_le32(out + 20, r->frames);
    halter_put_le32(out + 24, r->missed);
    out[28] = r->lead_mode;
    out[29] = r->export_state;
    halter_put_le16(out + 30, r->period_us);
}

halter_status_t halter_session_record_decode(halter_session_record_t *r,
                                             const uint8_t in[HALTER_SESSION_RECORD_SIZE])
{
    r->session_id = halter_get_le32(in);
    r->start_epoch = halter_get_le32(in + 4);
    r->end_epoch = halter_get_le32(in + 8);
    r->first_page = halter_get_le32(in + 12);
    r->last_page = halter_get_le32(in + 16);
    r->frames = halter_get_le32(in + 20);
    r->missed = halter_get_le32(in + 24);
    r->lead_mode = in[28];
    r->export_state = in[29];
    r->period_us = halter_get_le16(in + 30);
    if (r->period_us == 0u) {
        r->period_us = 3750u; /* written before the profile existed: D-9 */
    }
    return r->session_id != 0u && r->export_state <= HALTER_EXPORT_VERIFIED ? HALTER_OK
                                                                            : HALTER_ERR_FORMAT;
}

void halter_export_server_init(halter_export_server_t *s, halter_storage_t *st,
                               const halter_export_hooks_t *hooks, uint64_t device_uid,
                               const uint8_t fw_info[24])
{
    memset(s, 0, sizeof(*s));
    s->st = st;
    s->hooks = *hooks;
    s->device_uid = device_uid;
    memcpy(s->fw_info, fw_info, 24);
    s->highest_acked = 0xFFFFFFFFu;
}

/* Valid session records, ascending session id. Returns count. */
static unsigned load_sessions(halter_export_server_t *s, halter_session_record_t *out, unsigned max)
{
    unsigned n = 0;
    for (unsigned i = 0; i < HALTER_SESSION_RECORDS && n < max; i++) {
        uint8_t b[HALTER_SESSION_RECORD_SIZE];
        size_t len = 0;
        if (s->st->kv.ops->read(s->st->kv.ctx, (uint16_t)(HALTER_KV_KEY_SESSION_BASE + i), b,
                                sizeof(b), &len) == HALTER_OK &&
            len == sizeof(b) && halter_session_record_decode(&out[n], b) == HALTER_OK &&
            out[n].first_page <= out[n].last_page) {
            n++;
        }
    }
    for (unsigned i = 1; i < n; i++) { /* insertion sort */
        halter_session_record_t t = out[i];
        unsigned j = i;
        while (j > 0u && out[j - 1u].session_id > t.session_id) {
            out[j] = out[j - 1u];
            j--;
        }
        out[j] = t;
    }
    return n;
}

static bool find_session(halter_export_server_t *s, uint32_t id, halter_session_record_t *r)
{
    halter_session_record_t all[HALTER_SESSION_RECORDS];
    unsigned n = load_sessions(s, all, HALTER_SESSION_RECORDS);
    for (unsigned i = 0; i < n; i++) {
        if (all[i].session_id == id) {
            *r = all[i];
            return true;
        }
    }
    return false;
}

static void archive_identity(const halter_export_server_t *s, const halter_session_record_t *r,
                             uint8_t id[16])
{
    uint8_t in[20], d[32];
    put_le64(in, s->device_uid);
    halter_put_le32(in + 8, r->session_id);
    halter_put_le32(in + 12, r->first_page);
    halter_put_le32(in + 16, r->last_page);
    halter_sha256_t c;
    halter_sha256_init(&c);
    halter_sha256_update(&c, in, sizeof(in));
    halter_sha256_final(&c, d);
    memcpy(id, d, 16);
}

static halter_status_t respond(const halter_usb_hdr_t *req, uint8_t type, uint16_t status,
                               const uint8_t *payload, uint32_t plen, uint8_t *out, size_t cap,
                               size_t *out_len)
{
    halter_usb_hdr_t h = {.major = 1, .minor = 0, .frame_type = type,
                          .transfer_id = req != NULL ? req->transfer_id : 0u,
                          .sequence = req != NULL ? req->sequence : 0u,
                          .payload_length = plen, .status = status};
    return halter_usb_encode_frame(&h, payload, out, cap, out_len);
}

static halter_status_t error_frame(const halter_usb_hdr_t *req, uint16_t code, uint8_t *out,
                                   size_t cap, size_t *out_len)
{
    uint8_t p[8] = {0};
    halter_put_le16(p, code);
    p[2] = req != NULL ? req->frame_type : 0u;
    return respond(req, HALTER_USB_ERROR, code, p, sizeof(p), out, cap, out_len);
}

#define REPLY(status, payload, len) \
    respond(req, (uint8_t)(req->frame_type | HALTER_USB_RESPONSE), (status), (payload), (len), out, cap, out_len)

static halter_status_t begin_export(halter_export_server_t *s, const halter_usb_hdr_t *req,
                                    const uint8_t *p, uint8_t *out, size_t cap, size_t *out_len)
{
    if (req->payload_length != 48u) {
        return REPLY(HALTER_USB_ERR_BAD_LENGTH, NULL, 0);
    }
    if (s->hooks.acquisition_active(s->hooks.ctx)) {
        return REPLY(HALTER_USB_ERR_ACQUISITION_ACTIVE, NULL, 0);
    }
    if (p[44] != 1u) {
        return REPLY(HALTER_USB_ERR_UNSUPPORTED_VERSION, NULL, 0);
    }
    uint32_t session = halter_get_le32(p);
    bool resume = (halter_get_le16(p + 46) & 1u) != 0u;
    halter_session_record_t r;
    if (!find_session(s, session, &r)) {
        return REPLY(HALTER_USB_ERR_UNKNOWN_ARCHIVE, NULL, 0);
    }
    uint8_t id[16];
    archive_identity(s, &r, id);
    if (resume && memcmp(id, p + 16, 16) != 0) {
        s->active = false;
        return REPLY(HALTER_USB_ERR_ARCHIVE_CHANGED, NULL, 0); /* host keeps file unverified */
    }

    halter_archive_meta_t meta = {.device_uid = s->device_uid, .session_id = session,
                                  .export_utc = r.end_epoch, /* stable: resumable identity */
                                  .channel_order = {1, 0xFF, 0xFF}, .sample_period_us = r.period_us};
    memcpy(meta.archive_id, id, 16);
    halter_archive_source_t src;
    s->hooks.lock(s->hooks.ctx);
    halter_status_t st = halter_session_source_init_range(&s->src, s->st, session, r.first_page,
                                                          r.last_page, &src);
    if (st == HALTER_OK) {
        st = halter_archive_prepare(&s->ar, &src, &meta);
    }
    s->hooks.unlock(s->hooks.ctx);
    if (st != HALTER_OK) {
        s->active = false;
        return REPLY(HALTER_USB_ERR_INTERNAL, NULL, 0);
    }

    s->active = true;
    s->complete = false;
    s->session_id = session;
    s->chunk_count = (uint32_t)((s->ar.total_length + HALTER_USB_CHUNK_SIZE - 1u) / HALTER_USB_CHUNK_SIZE);
    if (resume) {
        s->transfer_id = get_le64(p + 32);
        uint32_t hv = halter_get_le32(p + 40);
        s->highest_acked = (hv == 0xFFFFFFFFu || hv < s->chunk_count) ? hv : 0xFFFFFFFFu;
    } else {
        s->transfer_counter++;
        s->transfer_id = (s->device_uid ^ ((uint64_t)s->transfer_counter << 40) ^
                          (uint64_t)s->hooks.now(s->hooks.ctx)) | 1u;
        s->highest_acked = 0xFFFFFFFFu;
    }
    uint8_t res[80] = {0};
    memcpy(res, id, 16);
    put_le64(res + 16, s->transfer_id);
    put_le64(res + 24, s->ar.total_length);
    halter_put_le32(res + 32, HALTER_USB_CHUNK_SIZE);
    halter_put_le32(res + 36, s->chunk_count);
    halter_put_le32(res + 40, s->highest_acked + 1u); /* next chunk (0 when none acked) */
    res[44] = 1;
    res[45] = 0;
    memcpy(res + 48, s->ar.sha256, 32);
    halter_usb_hdr_t rh = *req;
    rh.transfer_id = s->transfer_id;
    return respond(&rh, (uint8_t)(req->frame_type | HALTER_USB_RESPONSE), HALTER_USB_OK, res,
                   sizeof(res), out, cap, out_len);
}

static halter_status_t read_chunk(halter_export_server_t *s, const halter_usb_hdr_t *req,
                                  const uint8_t *p, uint8_t *out, size_t cap, size_t *out_len)
{
    if (req->payload_length != 16u) {
        return REPLY(HALTER_USB_ERR_BAD_LENGTH, NULL, 0);
    }
    if (!s->active || req->transfer_id != s->transfer_id) {
        return REPLY(HALTER_USB_ERR_TRANSFER_MISMATCH, NULL, 0);
    }
    if (s->hooks.acquisition_active(s->hooks.ctx)) {
        s->active = false;
        return REPLY(HALTER_USB_ERR_ACQUISITION_ACTIVE, NULL, 0);
    }
    uint32_t idx = halter_get_le32(p);
    uint64_t off = get_le64(p + 8);
    if (idx >= s->chunk_count || off != (uint64_t)idx * HALTER_USB_CHUNK_SIZE) {
        return REPLY(HALTER_USB_ERR_INVALID_OFFSET, NULL, 0);
    }
    size_t got = 0;
    s->hooks.lock(s->hooks.ctx);
    halter_status_t st = halter_archive_read(&s->ar, off, s->chunk, HALTER_USB_CHUNK_SIZE, &got);
    s->hooks.unlock(s->hooks.ctx);
    if (st != HALTER_OK || got == 0u) {
        return REPLY(HALTER_USB_ERR_INTERNAL, NULL, 0);
    }
    /* EXPORT_DATA: chunk index, offset, length, chunk CRC, data. Built in place in out. */
    static uint8_t payload[HALTER_USB_MAX_PAYLOAD];
    halter_put_le32(payload, idx);
    put_le64(payload + 4, off);
    halter_put_le16(payload + 12, (uint16_t)got);
    halter_put_le32(payload + 14, halter_crc32(s->chunk, got));
    memcpy(payload + HALTER_USB_CHUNK_META, s->chunk, got);
    return respond(req, HALTER_USB_EXPORT_DATA, HALTER_USB_OK, payload,
                   (uint32_t)(HALTER_USB_CHUNK_META + got), out, cap, out_len);
}

static halter_status_t transfer_status(halter_export_server_t *s, const halter_usb_hdr_t *req,
                                       uint8_t *out, size_t cap, size_t *out_len)
{
    uint8_t res[44] = {0};
    res[0] = !s->active ? 0u : (s->complete ? 2u : 1u);
    if (s->active) {
        memcpy(res + 4, s->ar.meta.archive_id, 16);
        put_le64(res + 20, s->transfer_id);
        halter_put_le32(res + 28, s->highest_acked + 1u);
        halter_put_le32(res + 32, s->chunk_count);
        halter_put_le32(res + 36, s->highest_acked);
    }
    return REPLY(HALTER_USB_OK, res, sizeof(res));
}

halter_status_t halter_export_handle(halter_export_server_t *s, const halter_usb_hdr_t *req,
                                     const uint8_t *p, uint16_t err_status, uint8_t *out,
                                     size_t cap, size_t *out_len)
{
    if (s == NULL || out == NULL || out_len == NULL) {
        return HALTER_ERR_ARG;
    }
    if (err_status != 0u || req == NULL) {
        return error_frame(NULL, err_status != 0u ? err_status : HALTER_USB_ERR_INTERNAL, out, cap,
                           out_len);
    }
    switch (req->frame_type) {
    case HALTER_USB_HELLO: {
        uint8_t res[16] = {0};
        res[0] = 1;
        halter_put_le32(res + 4, HALTER_USB_MAX_FRAME);
        halter_put_le16(res + 8, HALTER_USB_MAX_CONTROL_PAYLOAD);
        halter_put_le16(res + 10, HALTER_USB_CHUNK_SIZE);
        halter_put_le32(res + 12, 0x1u); /* stored RAW24 export */
        return REPLY(HALTER_USB_OK, res, sizeof(res));
    }
    case HALTER_USB_GET_DEVICE_INFO: {
        uint8_t res[36] = {0};
        put_le64(res, s->device_uid);
        memcpy(res + 8, s->fw_info, 24);
        res[32] = s->hooks.acquisition_active(s->hooks.ctx) ? 1u : 0u;
        res[35] = s->hooks.now(s->hooks.ctx) != 0u ? 2u : 0u;
        return REPLY(HALTER_USB_OK, res, sizeof(res));
    }
    case HALTER_USB_LIST_RECORDINGS: {
        if (req->payload_length != 8u) {
            return REPLY(HALTER_USB_ERR_BAD_LENGTH, NULL, 0);
        }
        halter_session_record_t all[HALTER_SESSION_RECORDS];
        unsigned n = load_sessions(s, all, HALTER_SESSION_RECORDS);
        uint32_t token = halter_get_le32(p);
        uint16_t max = halter_get_le16(p + 4);
        static uint8_t res[8u + 15u * 64u];
        memset(res, 0, sizeof(res));
        unsigned count = 0;
        for (unsigned i = token; i < n && count < 15u && count < max; i++, count++) {
            uint8_t *e = res + 8u + 64u * count;
            const halter_session_record_t *r = &all[i];
            halter_put_le32(e, r->session_id);
            halter_put_le32(e + 4, r->start_epoch);
            halter_put_le32(e + 8, r->end_epoch);
            e[12] = r->lead_mode;
            e[13] = 1;
            e[14] = r->export_state;
            halter_put_le16(e + 18, (uint16_t)(r->first_page / s->st->pages_per_block));
            halter_put_le16(e + 20, (uint16_t)(r->last_page / s->st->pages_per_block));
            halter_put_le32(e + 24, r->last_page - r->first_page + 1u);
            halter_put_le32(e + 28, r->frames);
            halter_put_le32(e + 32, r->missed);
            halter_put_le32(e + 36, 0xFFFFFFFFu); /* invalid pages: known after export */
            put_le64(e + 40, (uint64_t)(r->last_page - r->first_page + 1u) * s->st->page_size);
        }
        uint32_t next = (token + count < n) ? token + count : 0u;
        halter_put_le32(res, next);
        halter_put_le16(res + 4, (uint16_t)count);
        return REPLY(HALTER_USB_OK, res, 8u + 64u * count);
    }
    case HALTER_USB_BEGIN_EXPORT:
        return begin_export(s, req, p, out, cap, out_len);
    case HALTER_USB_READ_EXPORT_CHUNK:
        return read_chunk(s, req, p, out, cap, out_len);
    case HALTER_USB_ACK_VERIFIED_CHUNK: {
        if (req->payload_length != 16u) {
            return REPLY(HALTER_USB_ERR_BAD_LENGTH, NULL, 0);
        }
        if (!s->active || req->transfer_id != s->transfer_id) {
            return REPLY(HALTER_USB_ERR_TRANSFER_MISMATCH, NULL, 0);
        }
        uint32_t idx = halter_get_le32(p);
        if (idx >= s->chunk_count || get_le64(p + 8) != (uint64_t)idx * HALTER_USB_CHUNK_SIZE) {
            return REPLY(HALTER_USB_ERR_INVALID_OFFSET, NULL, 0);
        }
        if (idx == s->highest_acked + 1u) {
            s->highest_acked = idx; /* contiguous only; duplicates and gaps change nothing */
        }
        uint8_t res[8] = {0};
        halter_put_le32(res, s->highest_acked);
        return REPLY(HALTER_USB_OK, res, sizeof(res));
    }
    case HALTER_USB_GET_TRANSFER_STATUS:
        return transfer_status(s, req, out, cap, out_len);
    case HALTER_USB_FINALIZE_EXPORT: {
        if (req->payload_length != 56u) {
            return REPLY(HALTER_USB_ERR_BAD_LENGTH, NULL, 0);
        }
        if (!s->active || req->transfer_id != s->transfer_id) {
            return REPLY(HALTER_USB_ERR_TRANSFER_MISMATCH, NULL, 0);
        }
        if (memcmp(p, s->ar.meta.archive_id, 16) != 0) {
            return REPLY(HALTER_USB_ERR_UNKNOWN_ARCHIVE, NULL, 0);
        }
        if (s->highest_acked + 1u != s->chunk_count) {
            return REPLY(HALTER_USB_ERR_INVALID_OFFSET, NULL, 0); /* not every chunk acknowledged */
        }
        bool match = memcmp(p + 16, s->ar.sha256, 32) == 0 && get_le64(p + 48) == s->ar.total_length;
        if (match && !s->complete) {
            s->hooks.lock(s->hooks.ctx);
            s->hooks.export_verified(s->hooks.ctx, s->session_id, s->ar.sha256);
            s->hooks.unlock(s->hooks.ctx);
            s->complete = true; /* verified only: never authorizes reclamation */
        }
        uint8_t res[44] = {0};
        res[0] = match ? 1u : 0u;
        memcpy(res + 4, s->ar.sha256, 32);
        put_le64(res + 36, s->ar.total_length);
        return REPLY(HALTER_USB_OK, res, sizeof(res));
    }
    case HALTER_USB_CANCEL_TRANSFER:
        s->active = false;
        return REPLY(HALTER_USB_OK, NULL, 0);
    case HALTER_USB_AUTHORIZE_RECLAMATION:
        return REPLY(HALTER_USB_ERR_RECLAMATION_DISABLED, NULL, 0);
    case HALTER_USB_GET_CONFIGURATION:
    case HALTER_USB_SET_CONFIGURATION: {
        if (s->hooks.config == NULL) {
            return error_frame(req, HALTER_USB_ERR_UNKNOWN_FRAME_TYPE, out, cap, out_len);
        }
        static const uint16_t k_status[] = {
            [HALTER_CFG_OK] = HALTER_USB_OK,
            [HALTER_CFG_BAD_LENGTH] = HALTER_USB_ERR_BAD_LENGTH,
            [HALTER_CFG_INVALID_ARGUMENT] = HALTER_USB_ERR_INVALID_ARGUMENT,
            [HALTER_CFG_INVALID_STATE] = HALTER_USB_ERR_ACQUISITION_ACTIVE,
            [HALTER_CFG_VERSION_MISMATCH] = HALTER_USB_ERR_BUSY,
            [HALTER_CFG_STORAGE_FAILED] = HALTER_USB_ERR_INTERNAL,
        };
        uint8_t res[HALTER_CONFIG_RESULT_MAX];
        size_t n = 0;
        halter_cfg_result_t r =
            s->hooks.config(s->hooks.ctx, req->frame_type == HALTER_USB_SET_CONFIGURATION, p,
                            req->payload_length, res, sizeof(res), &n);
        return REPLY(k_status[r], res, r == HALTER_CFG_OK ? (uint32_t)n : 0u);
    }
    default:
        return error_frame(req, HALTER_USB_ERR_UNKNOWN_FRAME_TYPE, out, cap, out_len);
    }
}

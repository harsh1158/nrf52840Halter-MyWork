/*
 * USB export protocol server (USB ICD v0.1 + v0.2 draft s3-s4). Transport-free:
 * the caller feeds received frames and sends the response frame it returns.
 *
 * Rules enforced here:
 * - export only while acquisition is stopped (ERR_ACQUISITION_ACTIVE);
 * - one transfer at a time; frames for another transfer_id are rejected;
 * - resume re-derives the archive and refuses it if the source changed;
 * - FINALIZE match records "export verified" but never authorizes reclamation;
 * - AUTHORIZE_RECLAMATION is always refused in V1.
 * Authentication is OPEN (production security design); engineering builds run
 * without it and must not be used with patient data.
 */
#ifndef HALTER_EXPORT_SERVER_H
#define HALTER_EXPORT_SERVER_H

#include <stdbool.h>
#include <stdint.h>

#include "halter/app/config.h"
#include "halter/storage/storage.h"
#include "halter/usb/archive.h"
#include "halter/usb/session_source.h"
#include "halter/usb/usb_proto.h"

/* Session record (internal flash; NAND v0.6 s6, 32 bytes). */
#define HALTER_SESSION_RECORD_SIZE 32u
#define HALTER_KV_KEY_SESSION_BASE 0x0110u
#define HALTER_SESSION_RECORDS 16u
#define HALTER_EXPORT_NONE 0u
#define HALTER_EXPORT_IN_PROGRESS 1u
#define HALTER_EXPORT_VERIFIED 2u

typedef struct {
    uint32_t session_id;
    uint32_t start_epoch, end_epoch;
    uint32_t first_page, last_page; /* NAND page addresses; first = 0xFFFFFFFF if none yet */
    uint32_t frames, missed;
    uint8_t lead_mode;
    uint8_t export_state;
    uint16_t period_us; /* recording profile; records without it decode as 3750 (D-9) */
} halter_session_record_t;

void halter_session_record_encode(const halter_session_record_t *r,
                                  uint8_t out[HALTER_SESSION_RECORD_SIZE]);
halter_status_t halter_session_record_decode(halter_session_record_t *r,
                                             const uint8_t in[HALTER_SESSION_RECORD_SIZE]);

/* Platform hooks. */
typedef struct {
    void *ctx;
    void (*lock)(void *ctx);   /* storage single-writer lock */
    void (*unlock)(void *ctx);
    bool (*acquisition_active)(void *ctx);
    uint32_t (*now)(void *ctx); /* UTC seconds, 0 if unknown */
    /* Called (storage locked) when an export is verified, to persist and log it. */
    void (*export_verified)(void *ctx, uint32_t session_id, const uint8_t sha256[32]);
    /* GET/SET_CONFIGURATION (frame types 0x10/0x11); NULL = not supported. */
    halter_cfg_result_t (*config)(void *ctx, bool set, const uint8_t *req, size_t len,
                                  uint8_t *res, size_t cap, size_t *res_len);
} halter_export_hooks_t;

typedef struct {
    halter_storage_t *st;
    halter_export_hooks_t hooks;
    uint64_t device_uid;
    uint8_t fw_info[24];
    /* Active transfer. */
    bool active;
    uint64_t transfer_id;
    uint32_t session_id;
    uint32_t chunk_count;
    uint32_t highest_acked; /* 0xFFFFFFFF none */
    bool complete;
    uint32_t transfer_counter;
    halter_session_source_t src;
    halter_archive_t ar;
    uint8_t chunk[HALTER_USB_CHUNK_SIZE];
} halter_export_server_t;

void halter_export_server_init(halter_export_server_t *s, halter_storage_t *st,
                               const halter_export_hooks_t *hooks, uint64_t device_uid,
                               const uint8_t fw_info[24]);

/*
 * Handle one received frame; writes one response frame into out (cap >= HALTER_USB_MAX_FRAME).
 * err_status != 0 means the frame could not be attributed (framing error): an ERROR
 * frame is produced.
 */
halter_status_t halter_export_handle(halter_export_server_t *s, const halter_usb_hdr_t *req,
                                     const uint8_t *payload, uint16_t err_status, uint8_t *out,
                                     size_t cap, size_t *out_len);

#endif /* HALTER_EXPORT_SERVER_H */

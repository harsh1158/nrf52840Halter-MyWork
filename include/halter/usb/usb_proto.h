/*
 * HALTER USB export protocol framing (USB ICD v0.1 s3, v0.2 draft s3).
 *
 * Frame: 32-byte header (magic "HLTR", version, type, flags, transfer_id,
 * sequence, payload_length, status, reserved, header CRC-32 over bytes 0..27),
 * payload, payload CRC-32. Little-endian. Frames are a byte stream across USB
 * packets; the receive parser reassembles them from arbitrary chunks.
 */
#ifndef HALTER_USB_PROTO_H
#define HALTER_USB_PROTO_H

#include <stddef.h>
#include <stdint.h>

#include "halter/common/halter_status.h"

#define HALTER_USB_HDR_SIZE 32u
#define HALTER_USB_TRAILER_SIZE 4u
#define HALTER_USB_MAX_CONTROL_PAYLOAD 1024u
#define HALTER_USB_CHUNK_SIZE 4096u
#define HALTER_USB_CHUNK_META 18u
#define HALTER_USB_MAX_PAYLOAD (HALTER_USB_CHUNK_META + HALTER_USB_CHUNK_SIZE) /* 4114 */
#define HALTER_USB_MAX_FRAME (HALTER_USB_HDR_SIZE + HALTER_USB_MAX_PAYLOAD + HALTER_USB_TRAILER_SIZE)

/* Frame types (ICD s4; responses = request | 0x80, v0.2 s3). */
#define HALTER_USB_HELLO 0x01u
#define HALTER_USB_GET_DEVICE_INFO 0x02u
#define HALTER_USB_LIST_RECORDINGS 0x05u
#define HALTER_USB_BEGIN_EXPORT 0x06u
#define HALTER_USB_READ_EXPORT_CHUNK 0x07u
#define HALTER_USB_EXPORT_DATA 0x08u
#define HALTER_USB_ACK_VERIFIED_CHUNK 0x09u
#define HALTER_USB_GET_TRANSFER_STATUS 0x0Au
#define HALTER_USB_FINALIZE_EXPORT 0x0Bu
#define HALTER_USB_CANCEL_TRANSFER 0x0Cu
#define HALTER_USB_AUTHORIZE_RECLAMATION 0x0Du
#define HALTER_USB_GET_CONFIGURATION 0x10u
#define HALTER_USB_SET_CONFIGURATION 0x11u
#define HALTER_USB_ERROR 0x7Fu
#define HALTER_USB_RESPONSE 0x80u

/* Status codes (ICD s7). */
#define HALTER_USB_OK 0x0000u
#define HALTER_USB_ERR_BAD_MAGIC 0x0100u
#define HALTER_USB_ERR_BAD_HEADER_CRC 0x0101u
#define HALTER_USB_ERR_BAD_PAYLOAD_CRC 0x0102u
#define HALTER_USB_ERR_BAD_LENGTH 0x0103u
#define HALTER_USB_ERR_UNSUPPORTED_VERSION 0x0104u
#define HALTER_USB_ERR_UNKNOWN_FRAME_TYPE 0x0105u
#define HALTER_USB_ERR_INVALID_ARGUMENT 0x0106u /* v0.2 draft: configuration */
#define HALTER_USB_ERR_ACQUISITION_ACTIVE 0x0300u
#define HALTER_USB_ERR_UNKNOWN_ARCHIVE 0x0301u
#define HALTER_USB_ERR_ARCHIVE_CHANGED 0x0302u
#define HALTER_USB_ERR_INVALID_OFFSET 0x0303u
#define HALTER_USB_ERR_TRANSFER_MISMATCH 0x0304u
#define HALTER_USB_ERR_RECLAMATION_DISABLED 0x0305u
#define HALTER_USB_ERR_BUSY 0x0400u
#define HALTER_USB_ERR_INTERNAL 0x0500u

typedef struct {
    uint8_t major, minor;
    uint8_t frame_type;
    uint8_t flags;
    uint64_t transfer_id;
    uint32_t sequence;
    uint32_t payload_length;
    uint16_t status;
} halter_usb_hdr_t;

/* Build a complete frame (header CRC and payload CRC computed). */
halter_status_t halter_usb_encode_frame(const halter_usb_hdr_t *h, const uint8_t *payload,
                                        uint8_t *out, size_t cap, size_t *len);

/* Receive parser. max_payload bounds what the receiver accepts. */
typedef struct {
    uint8_t buf[HALTER_USB_HDR_SIZE + HALTER_USB_MAX_PAYLOAD + HALTER_USB_TRAILER_SIZE];
    size_t have;
    uint32_t max_payload;
    uint32_t dropped_bytes; /* discarded while resynchronising */
    size_t done;            /* bytes of the last returned frame, dropped on next feed */
} halter_usb_rx_t;

void halter_usb_rx_init(halter_usb_rx_t *rx, uint32_t max_payload);

/*
 * Feed received bytes. Consumes up to len bytes (*used). Returns:
 *  HALTER_OK          a complete valid frame: *hdr, *payload (points into rx, valid until the
 *                     next feed call)
 *  HALTER_ERR_LENGTH  need more bytes (all consumed)
 *  HALTER_ERR_FORMAT  framing error; *err_status holds the ICD error code and the
 *                     bad bytes were dropped (state unchanged otherwise)
 */
halter_status_t halter_usb_rx_feed(halter_usb_rx_t *rx, const uint8_t *data, size_t len,
                                   size_t *used, halter_usb_hdr_t *hdr, const uint8_t **payload,
                                   uint16_t *err_status);

#endif /* HALTER_USB_PROTO_H */

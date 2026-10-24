/*
 * HALTER BLE wire codec (BLE ICD v0.3 draft + wire schema v0.1, D-9 period field).
 * Little-endian, field by field. Transport (GATT) is separate.
 */
#ifndef HALTER_BLE_PROTO_H
#define HALTER_BLE_PROTO_H

#include <stddef.h>
#include <stdint.h>

#include "halter/common/halter_status.h"

#define HALTER_BLE_PROTO_MAJOR 1u
#define HALTER_BLE_PROTO_MINOR 0u
#define HALTER_BLE_CMD_HDR_SIZE 10u
#define HALTER_BLE_RES_HDR_SIZE 12u
#define HALTER_BLE_CAPS_SIZE 20u
#define HALTER_BLE_STATUS_SIZE 72u
#define HALTER_BLE_LIVE_HDR_SIZE 23u
#define HALTER_BLE_SUBSCRIBE_RES_SIZE 16u
#define HALTER_BLE_ATT_OVERHEAD 3u
#define HALTER_BLE_MIN_LIVE_MTU 64u
#define HALTER_BLE_MAX_BATCH 24u
#define HALTER_BLE_FRAGMENT_ENVELOPE 0xF1u

/* Opcodes (ICD section 5.3 / 4). */
#define HALTER_OP_GET_CAPABILITIES 0x0001u
#define HALTER_OP_GET_STATUS 0x0002u
#define HALTER_OP_SUBSCRIBE_LIVE 0x0003u
#define HALTER_OP_UNSUBSCRIBE_LIVE 0x0004u

/* Result codes (ICD section 10). */
#define HALTER_RES_OK 0x0000u
#define HALTER_RES_ERR_INVALID_LENGTH 0x0100u
#define HALTER_RES_ERR_UNSUPPORTED_VERSION 0x0101u
#define HALTER_RES_ERR_UNKNOWN_OPCODE 0x0102u
#define HALTER_RES_ERR_INVALID_ARGUMENT 0x0103u
#define HALTER_RES_ERR_NOT_AUTHORIZED 0x0201u
#define HALTER_RES_ERR_INVALID_STATE 0x0300u
#define HALTER_RES_ERR_MTU_TOO_SMALL 0x0400u

typedef struct {
    uint32_t feature_flags;
    uint16_t max_command_size;
    uint16_t minimum_live_att_mtu;
    uint16_t sample_period_us; /* D-9 */
    uint8_t max_channel_count;
    uint8_t supported_lead_modes_mask; /* bit n = LeadMode n */
    uint8_t sample_format;             /* 1 = signed 24-bit LE */
    uint8_t max_batch_sample_frames;
} halter_ble_caps_t;

typedef struct {
    uint16_t flags;
    uint32_t status_sequence;
    uint8_t device_state, recording_state, lead_mode, channel_count, lead_status_mask;
    uint8_t battery_percent, battery_state, storage_state, storage_percent_remaining;
    uint8_t rtc_valid, time_quality, active_fault_severity;
    uint16_t active_fault_code;
    uint8_t live_stream_state;
    uint64_t current_sample_index, utc_epoch_seconds;
    uint32_t utc_subsecond_ns;
    uint64_t assignment_id, session_id, segment_id;
    uint32_t estimated_remaining_seconds;
} halter_ble_status_t;

typedef struct {
    uint16_t flags; /* bit0 gap precedes, bit1 time anchor changed */
    uint32_t stream_id;
    uint32_t packet_sequence;
    uint64_t first_sample_index;
    uint8_t sample_count;
    uint8_t channel_count;
} halter_ble_live_hdr_t;

typedef struct {
    uint8_t major, minor;
    uint16_t opcode;
    uint32_t request_id;
    uint16_t payload_length;
} halter_ble_cmd_hdr_t;

halter_status_t halter_ble_encode_caps(const halter_ble_caps_t *c, uint8_t out[HALTER_BLE_CAPS_SIZE]);
halter_status_t halter_ble_encode_status(const halter_ble_status_t *s,
                                         uint8_t out[HALTER_BLE_STATUS_SIZE]);

/* Largest whole number of sample frames per notification for an ATT MTU; 0 if too small. */
uint8_t halter_ble_live_frames_for_mtu(uint16_t att_mtu, uint8_t channels);

/* Header + samples (sample_count * channels * 3 bytes of RAW24) into out; returns length. */
halter_status_t halter_ble_encode_live(const halter_ble_live_hdr_t *h, const uint8_t *samples,
                                       uint8_t *out, size_t cap, size_t *len);

/* Parse an unfragmented command. Fragments (0xF1) are reported as HALTER_ERR_UNSUPPORTED. */
halter_status_t halter_ble_parse_command(const uint8_t *buf, size_t len, halter_ble_cmd_hdr_t *h,
                                         const uint8_t **payload);

/* Result header followed by payload; returns total length. */
halter_status_t halter_ble_encode_result(const halter_ble_cmd_hdr_t *req, uint16_t result,
                                         const uint8_t *payload, uint16_t payload_len,
                                         uint8_t *out, size_t cap, size_t *len);

halter_status_t halter_ble_encode_subscribe_result(uint32_t stream_id, uint8_t frames,
                                                   uint8_t channels, uint64_t start_index,
                                                   uint8_t out[HALTER_BLE_SUBSCRIBE_RES_SIZE]);

#endif /* HALTER_BLE_PROTO_H */

#include "halter/ble/ble_proto.h"

#include <string.h>

#include "halter/util/le.h"

static void put_le64(uint8_t *p, uint64_t v)
{
    halter_put_le32(p, (uint32_t)v);
    halter_put_le32(p + 4, (uint32_t)(v >> 32));
}

halter_status_t halter_ble_encode_caps(const halter_ble_caps_t *c, uint8_t out[HALTER_BLE_CAPS_SIZE])
{
    if (c == NULL || out == NULL) {
        return HALTER_ERR_ARG;
    }
    memset(out, 0, HALTER_BLE_CAPS_SIZE);
    out[0] = 1; /* schema_version */
    out[1] = HALTER_BLE_CAPS_SIZE;
    out[2] = HALTER_BLE_PROTO_MAJOR;
    out[3] = HALTER_BLE_PROTO_MINOR;
    halter_put_le32(out + 4, c->feature_flags);
    halter_put_le16(out + 8, c->max_command_size);
    halter_put_le16(out + 10, c->minimum_live_att_mtu);
    halter_put_le16(out + 12, c->sample_period_us);
    out[14] = c->max_channel_count;
    out[15] = c->supported_lead_modes_mask;
    out[16] = c->sample_format;
    out[17] = c->max_batch_sample_frames;
    return HALTER_OK;
}

halter_status_t halter_ble_encode_status(const halter_ble_status_t *s,
                                         uint8_t out[HALTER_BLE_STATUS_SIZE])
{
    if (s == NULL || out == NULL) {
        return HALTER_ERR_ARG;
    }
    memset(out, 0, HALTER_BLE_STATUS_SIZE);
    out[0] = 1;
    out[1] = HALTER_BLE_STATUS_SIZE;
    halter_put_le16(out + 2, s->flags);
    halter_put_le32(out + 4, s->status_sequence);
    out[8] = s->device_state;
    out[9] = s->recording_state;
    out[10] = s->lead_mode;
    out[11] = s->channel_count;
    out[12] = s->lead_status_mask;
    out[13] = s->battery_percent;
    out[14] = s->battery_state;
    out[15] = s->storage_state;
    out[16] = s->storage_percent_remaining;
    out[17] = s->rtc_valid;
    out[18] = s->time_quality;
    out[19] = s->active_fault_severity;
    halter_put_le16(out + 20, s->active_fault_code);
    out[22] = s->live_stream_state;
    put_le64(out + 24, s->current_sample_index);
    put_le64(out + 32, s->utc_epoch_seconds);
    halter_put_le32(out + 40, s->utc_subsecond_ns);
    put_le64(out + 44, s->assignment_id);
    put_le64(out + 52, s->session_id);
    put_le64(out + 60, s->segment_id);
    halter_put_le32(out + 68, s->estimated_remaining_seconds);
    return HALTER_OK;
}

uint8_t halter_ble_live_frames_for_mtu(uint16_t att_mtu, uint8_t channels)
{
    if (att_mtu < HALTER_BLE_MIN_LIVE_MTU || channels == 0u) {
        return 0;
    }
    uint32_t n = (att_mtu - HALTER_BLE_ATT_OVERHEAD - HALTER_BLE_LIVE_HDR_SIZE) / (3u * channels);
    return (uint8_t)(n > HALTER_BLE_MAX_BATCH ? HALTER_BLE_MAX_BATCH : n);
}

halter_status_t halter_ble_encode_live(const halter_ble_live_hdr_t *h, const uint8_t *samples,
                                       uint8_t *out, size_t cap, size_t *len)
{
    if (h == NULL || out == NULL || len == NULL || h->sample_count == 0u ||
        h->channel_count == 0u || h->sample_count > HALTER_BLE_MAX_BATCH || samples == NULL ||
        (h->flags & ~0x0003u) != 0u) {
        return HALTER_ERR_ARG;
    }
    size_t payload = (size_t)h->sample_count * h->channel_count * 3u;
    if (HALTER_BLE_LIVE_HDR_SIZE + payload > cap) {
        return HALTER_ERR_LENGTH;
    }
    out[0] = 1; /* frame_version */
    out[1] = 1; /* frame_type ECG */
    halter_put_le16(out + 2, h->flags);
    halter_put_le32(out + 4, h->stream_id);
    halter_put_le32(out + 8, h->packet_sequence);
    put_le64(out + 12, h->first_sample_index);
    out[20] = h->sample_count;
    out[21] = h->channel_count;
    out[22] = 1; /* signed 24-bit LE, interleaved by frame */
    memcpy(out + HALTER_BLE_LIVE_HDR_SIZE, samples, payload);
    *len = HALTER_BLE_LIVE_HDR_SIZE + payload;
    return HALTER_OK;
}

halter_status_t halter_ble_parse_command(const uint8_t *buf, size_t len, halter_ble_cmd_hdr_t *h,
                                         const uint8_t **payload)
{
    if (buf == NULL || h == NULL || payload == NULL) {
        return HALTER_ERR_ARG;
    }
    if (len < 1u) {
        return HALTER_ERR_LENGTH;
    }
    if (buf[0] == HALTER_BLE_FRAGMENT_ENVELOPE) {
        return HALTER_ERR_UNSUPPORTED; /* reassembly: WBS 1.5 */
    }
    if (len < HALTER_BLE_CMD_HDR_SIZE) {
        return HALTER_ERR_LENGTH;
    }
    h->major = buf[0];
    h->minor = buf[1];
    h->opcode = halter_get_le16(buf + 2);
    h->request_id = halter_get_le32(buf + 4);
    h->payload_length = halter_get_le16(buf + 8);
    if (h->major != HALTER_BLE_PROTO_MAJOR) {
        return HALTER_ERR_UNSUPPORTED;
    }
    if ((size_t)h->payload_length != len - HALTER_BLE_CMD_HDR_SIZE) {
        return HALTER_ERR_LENGTH;
    }
    *payload = buf + HALTER_BLE_CMD_HDR_SIZE;
    return HALTER_OK;
}

halter_status_t halter_ble_encode_result(const halter_ble_cmd_hdr_t *req, uint16_t result,
                                         const uint8_t *payload, uint16_t payload_len,
                                         uint8_t *out, size_t cap, size_t *len)
{
    if (req == NULL || out == NULL || len == NULL || (payload == NULL && payload_len != 0u)) {
        return HALTER_ERR_ARG;
    }
    if (HALTER_BLE_RES_HDR_SIZE + (size_t)payload_len > cap) {
        return HALTER_ERR_LENGTH;
    }
    out[0] = HALTER_BLE_PROTO_MAJOR;
    out[1] = HALTER_BLE_PROTO_MINOR;
    halter_put_le16(out + 2, req->opcode);
    halter_put_le32(out + 4, req->request_id);
    halter_put_le16(out + 8, result);
    halter_put_le16(out + 10, payload_len);
    if (payload_len != 0u) {
        memcpy(out + HALTER_BLE_RES_HDR_SIZE, payload, payload_len);
    }
    *len = HALTER_BLE_RES_HDR_SIZE + payload_len;
    return HALTER_OK;
}

halter_status_t halter_ble_encode_subscribe_result(uint32_t stream_id, uint8_t frames,
                                                   uint8_t channels, uint64_t start_index,
                                                   uint8_t out[HALTER_BLE_SUBSCRIBE_RES_SIZE])
{
    if (out == NULL) {
        return HALTER_ERR_ARG;
    }
    memset(out, 0, HALTER_BLE_SUBSCRIBE_RES_SIZE);
    halter_put_le32(out, stream_id);
    out[4] = frames;
    out[5] = channels;
    put_le64(out + 8, start_index);
    return HALTER_OK;
}

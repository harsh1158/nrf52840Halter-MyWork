/* BLE codec vs golden vectors packed from the baseline wire schema (tools/gen_ble_golden.py). */
#include <stdio.h>
#include <string.h>

#include "test_harness.h"

#include "halter/ble/ble_proto.h"
#include "halter/util/raw24.h"

static uint8_t g_gold[512];

static size_t load(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", HALTER_GOLDEN_DIR, name);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return 0;
    }
    size_t n = fread(g_gold, 1, sizeof(g_gold), f);
    fclose(f);
    return n;
}

static void test_caps(void)
{
    CHECK_EQ(load("ble_caps.bin"), HALTER_BLE_CAPS_SIZE);
    halter_ble_caps_t c = {.feature_flags = 0, .max_command_size = 512,
                           .minimum_live_att_mtu = 64, .sample_period_us = 3750,
                           .max_channel_count = 1, .supported_lead_modes_mask = 0x02,
                           .sample_format = 1, .max_batch_sample_frames = 24};
    uint8_t out[HALTER_BLE_CAPS_SIZE];
    CHECK_EQ(halter_ble_encode_caps(&c, out), HALTER_OK);
    CHECK(memcmp(out, g_gold, sizeof(out)) == 0);
}

static void test_status(void)
{
    CHECK_EQ(load("ble_status.bin"), HALTER_BLE_STATUS_SIZE);
    halter_ble_status_t s = {.flags = 1, .status_sequence = 0x01020304, .device_state = 2,
                             .recording_state = 1, .lead_mode = 1, .channel_count = 1,
                             .lead_status_mask = 3, .battery_percent = 255, .battery_state = 0,
                             .storage_state = 1, .storage_percent_remaining = 97, .rtc_valid = 1,
                             .time_quality = 2, .active_fault_severity = 0, .active_fault_code = 0,
                             .live_stream_state = 1, .current_sample_index = 0x0000000100000002ull,
                             .utc_epoch_seconds = 1800000000u, .utc_subsecond_ns = 750000000u,
                             .assignment_id = 42, .session_id = 9, .segment_id = 1,
                             .estimated_remaining_seconds = 0xFFFFFFFFu};
    uint8_t out[HALTER_BLE_STATUS_SIZE];
    CHECK_EQ(halter_ble_encode_status(&s, out), HALTER_OK);
    CHECK(memcmp(out, g_gold, sizeof(out)) == 0);
}

static void test_live_frame(void)
{
    CHECK_EQ(load("ble_live_24.bin"), 95);
    uint8_t samples[72];
    for (int v = -12; v < 12; v++) {
        (void)halter_raw24_encode(v * 1000, &samples[3 * (v + 12)]);
    }
    halter_ble_live_hdr_t h = {.flags = 1, .stream_id = 5, .packet_sequence = 77,
                               .first_sample_index = 266, .sample_count = 24, .channel_count = 1};
    uint8_t out[244];
    size_t len = 0;
    CHECK_EQ(halter_ble_encode_live(&h, samples, out, sizeof(out), &len), HALTER_OK);
    CHECK_EQ(len, 95);
    CHECK(memcmp(out, g_gold, len) == 0);
    /* Bounds: too small a buffer, reserved flag bits, zero samples. */
    CHECK_EQ(halter_ble_encode_live(&h, samples, out, 94, &len), HALTER_ERR_LENGTH);
    h.flags = 4;
    CHECK_EQ(halter_ble_encode_live(&h, samples, out, sizeof(out), &len), HALTER_ERR_ARG);
    h.flags = 0;
    h.sample_count = 0;
    CHECK_EQ(halter_ble_encode_live(&h, samples, out, sizeof(out), &len), HALTER_ERR_ARG);
}

static void test_mtu_batching(void)
{
    /* ICD 6.2: floor((MTU - 3 - 23) / (3 * channels)), max 24, none below MTU 64. */
    CHECK_EQ(halter_ble_live_frames_for_mtu(247, 3), 24);
    CHECK_EQ(halter_ble_live_frames_for_mtu(247, 1), 24);
    CHECK_EQ(halter_ble_live_frames_for_mtu(185, 3), 17);
    CHECK_EQ(halter_ble_live_frames_for_mtu(64, 3), 4);
    CHECK_EQ(halter_ble_live_frames_for_mtu(64, 1), 12);
    CHECK_EQ(halter_ble_live_frames_for_mtu(63, 1), 0);
    CHECK_EQ(halter_ble_live_frames_for_mtu(23, 1), 0);
}

static void test_command_parse_and_result(void)
{
    CHECK_EQ(load("ble_cmd_subscribe.bin"), 14);
    halter_ble_cmd_hdr_t h;
    const uint8_t *p = NULL;
    CHECK_EQ(halter_ble_parse_command(g_gold, 14, &h, &p), HALTER_OK);
    CHECK(h.opcode == HALTER_OP_SUBSCRIBE_LIVE && h.request_id == 0xA0B0C0D0u &&
          h.payload_length == 4 && p == g_gold + 10 && p[0] == 1);
    CHECK_EQ(halter_ble_parse_command(g_gold, 13, &h, &p), HALTER_ERR_LENGTH);
    uint8_t bad[14];
    memcpy(bad, g_gold, 14);
    bad[0] = 2;
    CHECK_EQ(halter_ble_parse_command(bad, 14, &h, &p), HALTER_ERR_UNSUPPORTED);
    bad[0] = HALTER_BLE_FRAGMENT_ENVELOPE;
    CHECK_EQ(halter_ble_parse_command(bad, 14, &h, &p), HALTER_ERR_UNSUPPORTED);
    CHECK_EQ(halter_ble_parse_command(bad, 0, &h, &p), HALTER_ERR_LENGTH);

    CHECK_EQ(halter_ble_parse_command(g_gold, 14, &h, &p), HALTER_OK);
    uint8_t sub[HALTER_BLE_SUBSCRIBE_RES_SIZE];
    CHECK_EQ(halter_ble_encode_subscribe_result(5, 24, 1, 266, sub), HALTER_OK);
    uint8_t out[64];
    size_t len = 0;
    CHECK_EQ(halter_ble_encode_result(&h, HALTER_RES_OK, sub, sizeof(sub), out, sizeof(out), &len),
             HALTER_OK);
    CHECK_EQ(load("ble_res_subscribe.bin"), 28);
    CHECK_EQ(len, 28);
    CHECK(memcmp(out, g_gold, len) == 0);
    CHECK_EQ(halter_ble_encode_result(&h, 0, sub, sizeof(sub), out, 27, &len), HALTER_ERR_LENGTH);
}

int main(void)
{
    RUN(test_caps);
    RUN(test_status);
    RUN(test_live_frame);
    RUN(test_mtu_batching);
    RUN(test_command_parse_and_result);
    return TEST_RESULT();
}

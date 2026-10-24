/* USB framing vs golden frames (tools/gen_usb_golden.py) and receive-parser robustness. */
#include <stdio.h>
#include <string.h>

#include "test_harness.h"

#include "halter/usb/usb_proto.h"
#include "halter/util/le.h"

static uint8_t g_gold[256];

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

static void test_encode_matches_golden(void)
{
    uint8_t p[8], out[128];
    size_t len = 0;
    halter_usb_hdr_t h = {.major = 1, .frame_type = HALTER_USB_HELLO, .sequence = 1, .payload_length = 8};
    p[0] = 1;
    p[1] = 0;
    halter_put_le16(p + 2, 0);
    halter_put_le32(p + 4, 4150);
    CHECK_EQ(halter_usb_encode_frame(&h, p, out, sizeof(out), &len), HALTER_OK);
    CHECK_EQ(load("usb_hello.bin"), len);
    CHECK(memcmp(out, g_gold, len) == 0);

    halter_usb_hdr_t e = {.major = 1, .frame_type = HALTER_USB_CANCEL_TRANSFER,
                          .transfer_id = 0x1122334455667788ull, .sequence = 9};
    CHECK_EQ(halter_usb_encode_frame(&e, NULL, out, sizeof(out), &len), HALTER_OK);
    CHECK_EQ(load("usb_cancel_empty.bin"), len);
    CHECK(memcmp(out, g_gold, len) == 0);
    CHECK_EQ(halter_usb_encode_frame(&h, p, out, len, &len), HALTER_ERR_LENGTH);
}

/* Feed a buffer in chunks of `step`; return frames parsed and errors seen. */
static void feed_all(halter_usb_rx_t *rx, const uint8_t *data, size_t n, size_t step,
                     int *frames, int *errors, uint16_t *last_err, uint8_t *last_type)
{
    size_t off = 0;
    while (off < n) {
        size_t chunk = (n - off < step) ? n - off : step;
        size_t pos = 0;
        while (pos < chunk) {
            size_t used = 0;
            halter_usb_hdr_t h;
            const uint8_t *pl = NULL;
            uint16_t err = 0;
            halter_status_t s = halter_usb_rx_feed(rx, data + off + pos, chunk - pos, &used, &h, &pl, &err);
            pos += used;
            if (s == HALTER_OK) {
                (*frames)++;
                *last_type = h.frame_type;
            } else if (s == HALTER_ERR_FORMAT) {
                (*errors)++;
                *last_err = err;
            } else {
                break; /* need more */
            }
        }
        off += chunk;
    }
}

static void test_parse_any_chunking(void)
{
    size_t n = load("usb_hello_resp.bin");
    static const size_t steps[] = {1, 7, 64, 1000};
    for (size_t i = 0; i < 4; i++) {
        halter_usb_rx_t rx;
        halter_usb_rx_init(&rx, HALTER_USB_MAX_CONTROL_PAYLOAD);
        int frames = 0, errors = 0;
        uint16_t err = 0;
        uint8_t type = 0;
        feed_all(&rx, g_gold, n, steps[i], &frames, &errors, &err, &type);
        CHECK(frames == 1 && errors == 0 && type == 0x81);
    }
    /* Payload content comes out intact. */
    halter_usb_rx_t rx;
    halter_usb_rx_init(&rx, HALTER_USB_MAX_CONTROL_PAYLOAD);
    size_t used = 0;
    halter_usb_hdr_t h;
    const uint8_t *pl = NULL;
    uint16_t err = 0;
    CHECK_EQ(halter_usb_rx_feed(&rx, g_gold, n, &used, &h, &pl, &err), HALTER_OK);
    CHECK(h.payload_length == 16 && halter_get_le16(pl + 10) == 4096 && used == n);
}

static void test_two_frames_and_garbage(void)
{
    uint8_t buf[256];
    size_t a = load("usb_hello.bin");
    memcpy(buf, "\x00\x48\x4C\x99garbage", 11); /* includes a false 'HL' start */
    memcpy(buf + 11, g_gold, a);
    size_t b = load("usb_cancel_empty.bin");
    memcpy(buf + 11 + a, g_gold, b);
    halter_usb_rx_t rx;
    halter_usb_rx_init(&rx, HALTER_USB_MAX_CONTROL_PAYLOAD);
    int frames = 0, errors = 0;
    uint16_t err = 0;
    uint8_t type = 0;
    feed_all(&rx, buf, 11 + a + b, 64, &frames, &errors, &err, &type);
    CHECK_EQ(frames, 2);
    CHECK(errors > 0 && err == HALTER_USB_ERR_BAD_MAGIC);
    CHECK_EQ(type, HALTER_USB_CANCEL_TRANSFER);
}

static void test_corruption_rejected(void)
{
    struct {
        size_t off;
        uint8_t xor_val;
        uint16_t expect;
    } cases[] = {
        {9, 0x01, HALTER_USB_ERR_BAD_HEADER_CRC},
        {32 + 3, 0x01, HALTER_USB_ERR_BAD_PAYLOAD_CRC},
        {40 + 2, 0x80, HALTER_USB_ERR_BAD_PAYLOAD_CRC},
    };
    for (size_t i = 0; i < 3; i++) {
        size_t n = load("usb_hello.bin");
        g_gold[cases[i].off] ^= cases[i].xor_val;
        halter_usb_rx_t rx;
        halter_usb_rx_init(&rx, HALTER_USB_MAX_CONTROL_PAYLOAD);
        int frames = 0, errors = 0;
        uint16_t err = 0;
        uint8_t type = 0;
        feed_all(&rx, g_gold, n, 64, &frames, &errors, &err, &type);
        CHECK_EQ(frames, 0);
        CHECK(errors > 0);
        if (i < 2) {
            CHECK_EQ(err == cases[i].expect || err == HALTER_USB_ERR_BAD_MAGIC, 1);
        }
    }
}

static void test_length_version_reserved(void)
{
    uint8_t out[64];
    size_t len = 0;
    halter_usb_rx_t rx;
    halter_usb_hdr_t h = {.major = 1, .frame_type = 1, .payload_length = 0};
    int frames, errors;
    uint16_t err;
    uint8_t type;

    /* Payload larger than the receiver allows: rejected from the header alone. */
    halter_usb_rx_init(&rx, 16);
    uint8_t big[20] = {0};
    h.payload_length = 20;
    static uint8_t bigframe[64];
    CHECK_EQ(halter_usb_encode_frame(&h, big, bigframe, sizeof(bigframe), &len), HALTER_OK);
    frames = errors = 0;
    err = 0;
    feed_all(&rx, bigframe, len, 64, &frames, &errors, &err, &type);
    CHECK(frames == 0 && err != 0);

    /* Unsupported major version. */
    h.payload_length = 0;
    h.major = 2;
    CHECK_EQ(halter_usb_encode_frame(&h, NULL, out, sizeof(out), &len), HALTER_OK);
    halter_usb_rx_init(&rx, 1024);
    frames = errors = 0;
    feed_all(&rx, out, len, 64, &frames, &errors, &err, &type);
    CHECK(frames == 0 && err == HALTER_USB_ERR_UNSUPPORTED_VERSION);

    /* Non-zero reserved flags. */
    h.major = 1;
    h.flags = 1;
    CHECK_EQ(halter_usb_encode_frame(&h, NULL, out, sizeof(out), &len), HALTER_OK);
    halter_usb_rx_init(&rx, 1024);
    frames = errors = 0;
    feed_all(&rx, out, len, 64, &frames, &errors, &err, &type);
    CHECK_EQ(frames, 0);
}

int main(void)
{
    RUN(test_encode_matches_golden);
    RUN(test_parse_any_chunking);
    RUN(test_two_frames_and_garbage);
    RUN(test_corruption_rejected);
    RUN(test_length_version_reserved);
    return TEST_RESULT();
}

#include "halter/usb/usb_proto.h"

#include <string.h>

#include "halter/util/crc32.h"
#include "halter/util/le.h"

static const uint8_t k_magic[4] = {'H', 'L', 'T', 'R'};

static void put_le64(uint8_t *p, uint64_t v)
{
    halter_put_le32(p, (uint32_t)v);
    halter_put_le32(p + 4, (uint32_t)(v >> 32));
}

static uint64_t get_le64(const uint8_t *p)
{
    return (uint64_t)halter_get_le32(p) | ((uint64_t)halter_get_le32(p + 4) << 32);
}

halter_status_t halter_usb_encode_frame(const halter_usb_hdr_t *h, const uint8_t *payload,
                                        uint8_t *out, size_t cap, size_t *len)
{
    if (h == NULL || out == NULL || len == NULL || (payload == NULL && h->payload_length != 0u) ||
        h->payload_length > HALTER_USB_MAX_PAYLOAD) {
        return HALTER_ERR_ARG;
    }
    size_t total = HALTER_USB_HDR_SIZE + h->payload_length + HALTER_USB_TRAILER_SIZE;
    if (total > cap) {
        return HALTER_ERR_LENGTH;
    }
    memcpy(out, k_magic, 4);
    out[4] = h->major;
    out[5] = h->minor;
    out[6] = h->frame_type;
    out[7] = h->flags;
    put_le64(out + 8, h->transfer_id);
    halter_put_le32(out + 16, h->sequence);
    halter_put_le32(out + 20, h->payload_length);
    halter_put_le16(out + 24, h->status);
    halter_put_le16(out + 26, 0);
    halter_put_le32(out + 28, halter_crc32(out, 28));
    if (h->payload_length != 0u) {
        memcpy(out + HALTER_USB_HDR_SIZE, payload, h->payload_length);
    }
    halter_put_le32(out + HALTER_USB_HDR_SIZE + h->payload_length,
                    halter_crc32(out + HALTER_USB_HDR_SIZE, h->payload_length));
    *len = total;
    return HALTER_OK;
}

void halter_usb_rx_init(halter_usb_rx_t *rx, uint32_t max_payload)
{
    memset(rx, 0, sizeof(*rx));
    rx->max_payload = max_payload > HALTER_USB_MAX_PAYLOAD ? HALTER_USB_MAX_PAYLOAD : max_payload;
}

/* Drop n bytes from the front of the buffer (resynchronise). */
static void drop(halter_usb_rx_t *rx, size_t n)
{
    memmove(rx->buf, rx->buf + n, rx->have - n);
    rx->have -= n;
    rx->dropped_bytes += (uint32_t)n;
}

halter_status_t halter_usb_rx_feed(halter_usb_rx_t *rx, const uint8_t *data, size_t len,
                                   size_t *used, halter_usb_hdr_t *hdr, const uint8_t **payload,
                                   uint16_t *err_status)
{
    if (rx == NULL || used == NULL || hdr == NULL || payload == NULL || err_status == NULL ||
        (data == NULL && len != 0u)) {
        return HALTER_ERR_ARG;
    }
    *used = 0;
    if (rx->done != 0u) {
        memmove(rx->buf, rx->buf + rx->done, rx->have - rx->done);
        rx->have -= rx->done;
        rx->done = 0;
    }
    for (;;) {
        /* Magic: drop bytes until the buffer starts with a magic prefix. */
        size_t m = 0;
        while (m < rx->have && m < 4u && rx->buf[m] == k_magic[m]) {
            m++;
        }
        if (m < rx->have && m < 4u) {
            /* Discard up to the next possible frame start in one step, so a burst of
             * garbage yields one error instead of one per byte. */
            size_t n = 1;
            while (n < rx->have && rx->buf[n] != k_magic[0]) {
                n++;
            }
            drop(rx, n);
            *err_status = HALTER_USB_ERR_BAD_MAGIC;
            return HALTER_ERR_FORMAT;
        }
        /* Take bytes up to what the current frame needs. */
        size_t need = HALTER_USB_HDR_SIZE;
        if (rx->have >= HALTER_USB_HDR_SIZE) {
            uint32_t plen = halter_get_le32(rx->buf + 20);
            if (halter_get_le32(rx->buf + 28) != halter_crc32(rx->buf, 28)) {
                drop(rx, 1);
                *err_status = HALTER_USB_ERR_BAD_HEADER_CRC;
                return HALTER_ERR_FORMAT;
            }
            if (plen > rx->max_payload) {
                drop(rx, HALTER_USB_HDR_SIZE);
                *err_status = HALTER_USB_ERR_BAD_LENGTH;
                return HALTER_ERR_FORMAT;
            }
            need = HALTER_USB_HDR_SIZE + plen + HALTER_USB_TRAILER_SIZE;
        }
        if (rx->have < need) {
            if (*used == len) {
                return HALTER_ERR_LENGTH;
            }
            size_t take = need - rx->have;
            if (take > len - *used) {
                take = len - *used;
            }
            memcpy(rx->buf + rx->have, data + *used, take);
            rx->have += take;
            *used += take;
            continue;
        }
        /* Complete frame: validate the rest. */
        uint32_t plen = halter_get_le32(rx->buf + 20);
        const uint8_t *p = rx->buf + HALTER_USB_HDR_SIZE;
        if (halter_get_le32(p + plen) != halter_crc32(p, plen)) {
            drop(rx, need);
            *err_status = HALTER_USB_ERR_BAD_PAYLOAD_CRC;
            return HALTER_ERR_FORMAT;
        }
        if (rx->buf[4] != 1u) {
            drop(rx, need);
            *err_status = HALTER_USB_ERR_UNSUPPORTED_VERSION;
            return HALTER_ERR_FORMAT;
        }
        if (rx->buf[7] != 0u || halter_get_le16(rx->buf + 26) != 0u) {
            drop(rx, need);
            *err_status = HALTER_USB_ERR_BAD_LENGTH; /* reserved fields must be zero */
            return HALTER_ERR_FORMAT;
        }
        hdr->major = rx->buf[4];
        hdr->minor = rx->buf[5];
        hdr->frame_type = rx->buf[6];
        hdr->flags = rx->buf[7];
        hdr->transfer_id = get_le64(rx->buf + 8);
        hdr->sequence = halter_get_le32(rx->buf + 16);
        hdr->payload_length = plen;
        hdr->status = halter_get_le16(rx->buf + 24);
        *payload = p;
        rx->done = need; /* dropped at the start of the next feed */
        return HALTER_OK;
    }
}

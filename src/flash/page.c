#include "halter/flash/page.h"

#include <string.h>

#include "halter/util/crc32.h"
#include "halter/util/le.h"
#include "halter/util/raw24.h"

/* Header offsets. */
enum {
    OFF_MAGIC = 0,
    OFF_VERSION = 2,
    OFF_TYPE = 3,
    OFF_MODE = 4,
    OFF_STATUS = 5,
    OFF_BATTERY = 6,
    OFF_FLASH_GOOD = 7,
    OFF_PAGE_SEQ = 8,
    OFF_SAMPLE_COUNT = 10,
    OFF_SESSION = 12,
    OFF_EPOCH_S = 16,
    OFF_EPOCH_MS = 20,
    OFF_EVENT_COUNT = 22,
    OFF_RESERVED_23 = 23,
    OFF_ACCEL_X = 24, /* EVENT page: first_event_sequence (4 bytes) */
    OFF_ACCEL_Y = 26,
    OFF_ACCEL_Z = 28, /* EVENT page: must be 0 */
    OFF_MISSED = 30,
};

/* Trailer offsets relative to the trailer start. */
enum {
    TRL_SIGNATURE = 0,
    TRL_SEQ_ECHO = 2,
};

#define MODE_LEAD_MASK 0x03u
#define MODE_RESERVED_MASK 0x0Cu
#define MODE_ENCODING_SHIFT 4u

unsigned halter_page_channels(uint8_t lead_mode)
{
    switch (lead_mode) {
    case HALTER_LEAD_ONE:
        return 1;
    case HALTER_LEAD_THREE:
        return 3;
    default:
        return 0;
    }
}

static int percent_ok(uint8_t v)
{
    return v <= 100u || v == HALTER_PERCENT_UNKNOWN;
}

/* Header rules shared by encode and decode. *samples_len receives the payload size. */
uint32_t halter_page_max_events(uint32_t page_size)
{
    if (!halter_page_size_valid(page_size)) {
        return 0;
    }
    uint32_t fit = HALTER_PAGE_BODY_SIZE(page_size) / HALTER_EVENT_SIZE;
    return fit < HALTER_PAGE_MAX_EVENTS ? fit : HALTER_PAGE_MAX_EVENTS;
}

uint32_t halter_page_max_frames(uint32_t page_size, uint8_t lead_mode)
{
    unsigned channels = halter_page_channels(lead_mode);
    if (!halter_page_size_valid(page_size) || channels == 0u) {
        return 0;
    }
    return HALTER_PAGE_BODY_SIZE(page_size) / (channels * HALTER_RAW24_BYTES);
}

static halter_status_t check_header(const halter_page_header_t *h, uint32_t page_size,
                                    size_t *samples_len)
{
    if ((h->status & HALTER_STATUS_RESERVED_MASK) != 0u || !percent_ok(h->battery_percent) ||
        !percent_ok(h->flash_good_percent) || h->epoch_ms > 999u) {
        return HALTER_ERR_FORMAT;
    }

    size_t payload = 0;
    if (h->page_type == HALTER_PAGE_TYPE_ECG) {
        unsigned channels = halter_page_channels(h->lead_mode);
        if (channels == 0u) {
            return HALTER_ERR_FORMAT;
        }
        if (h->encoding != HALTER_ENCODING_RAW24) {
            return HALTER_ERR_UNSUPPORTED;
        }
        if (h->sample_count == 0u || h->first_event_sequence != 0u) {
            return HALTER_ERR_FORMAT;
        }
        payload = (size_t)h->sample_count * channels * HALTER_RAW24_BYTES;
    } else if (h->page_type == HALTER_PAGE_TYPE_EVENT) {
        if (h->lead_mode != 0u || h->encoding != 0u || h->sample_count != 0u ||
            h->missed_count != 0u || h->accel_x != 0 || h->accel_y != 0 || h->accel_z != 0) {
            return HALTER_ERR_FORMAT;
        }
    } else {
        return HALTER_ERR_FORMAT;
    }

    if (payload + (size_t)h->event_count * HALTER_EVENT_SIZE > HALTER_PAGE_BODY_SIZE(page_size)) {
        return HALTER_ERR_LENGTH;
    }
    *samples_len = payload;
    return HALTER_OK;
}

static void read_event(const uint8_t *p, halter_event_t *ev)
{
    ev->code = halter_get_le16(p);
    ev->time_ref = halter_get_le16(p + 2);
    ev->data = halter_get_le32(p + 4);
}

static size_t event_offset(uint32_t page_size, uint8_t event_count, unsigned index)
{
    return HALTER_PAGE_TRAILER_OFFSET(page_size) - (size_t)event_count * HALTER_EVENT_SIZE +
           (size_t)index * HALTER_EVENT_SIZE;
}

/* Event rules shared by encode and decode: gap totals must match missed_count. */
static halter_status_t check_events(const halter_page_header_t *h, const halter_event_t *events)
{
    uint32_t missed_total = 0;
    for (unsigned i = 0; i < h->event_count; i++) {
        const halter_event_t *ev = &events[i];
        if (ev->code == 0u) {
            return HALTER_ERR_FORMAT;
        }
        if (h->page_type == HALTER_PAGE_TYPE_ECG) {
            if (ev->time_ref >= h->sample_count) {
                return HALTER_ERR_FORMAT;
            }
            if (ev->code == HALTER_EVENT_ACQUISITION_GAP) {
                if (ev->data == 0u || ev->data > 0xFFFFu - missed_total) {
                    return HALTER_ERR_FORMAT;
                }
                missed_total += ev->data;
            }
        } else if (ev->code == HALTER_EVENT_ACQUISITION_GAP) {
            return HALTER_ERR_FORMAT; /* gaps belong to the ECG page they affect */
        }
    }
    return missed_total == h->missed_count ? HALTER_OK : HALTER_ERR_FORMAT;
}

halter_status_t halter_page_encode(const halter_page_header_t *hdr, const uint8_t *samples,
                                   size_t samples_len, const halter_event_t *events,
                                   uint8_t *out, uint32_t page_size)
{
    if (!halter_page_size_valid(page_size)) {
        return HALTER_ERR_LENGTH;
    }
    if (hdr == NULL || out == NULL ||
        (samples == NULL && samples_len != 0u) || (events == NULL && hdr->event_count != 0u)) {
        return HALTER_ERR_ARG;
    }
    size_t expected = 0;
    halter_status_t st = check_header(hdr, page_size, &expected);
    if (st != HALTER_OK) {
        return st;
    }
    if (samples_len != expected) {
        return HALTER_ERR_LENGTH;
    }
    st = check_events(hdr, events);
    if (st != HALTER_OK) {
        return st;
    }

    memset(out, 0xFF, page_size);
    halter_put_le16(out + OFF_MAGIC, HALTER_PAGE_MAGIC);
    out[OFF_VERSION] = HALTER_PAGE_VERSION;
    out[OFF_TYPE] = hdr->page_type;
    out[OFF_MODE] = (uint8_t)(hdr->lead_mode | (hdr->encoding << MODE_ENCODING_SHIFT));
    out[OFF_STATUS] = hdr->status;
    out[OFF_BATTERY] = hdr->battery_percent;
    out[OFF_FLASH_GOOD] = hdr->flash_good_percent;
    halter_put_le16(out + OFF_PAGE_SEQ, hdr->page_sequence);
    halter_put_le16(out + OFF_SAMPLE_COUNT, hdr->sample_count);
    halter_put_le32(out + OFF_SESSION, hdr->session_id);
    halter_put_le32(out + OFF_EPOCH_S, hdr->epoch_seconds);
    halter_put_le16(out + OFF_EPOCH_MS, hdr->epoch_ms);
    out[OFF_EVENT_COUNT] = hdr->event_count;
    out[OFF_RESERVED_23] = 0;
    if (hdr->page_type == HALTER_PAGE_TYPE_ECG) {
        halter_put_le16(out + OFF_ACCEL_X, (uint16_t)hdr->accel_x);
        halter_put_le16(out + OFF_ACCEL_Y, (uint16_t)hdr->accel_y);
        halter_put_le16(out + OFF_ACCEL_Z, (uint16_t)hdr->accel_z);
    } else {
        halter_put_le32(out + OFF_ACCEL_X, hdr->first_event_sequence);
        halter_put_le16(out + OFF_ACCEL_Z, 0);
    }
    halter_put_le16(out + OFF_MISSED, hdr->missed_count);

    if (samples_len != 0u) {
        memcpy(out + HALTER_PAGE_HEADER_SIZE, samples, samples_len);
    }
    for (unsigned i = 0; i < hdr->event_count; i++) {
        uint8_t *p = out + event_offset(page_size, hdr->event_count, i);
        halter_put_le16(p, events[i].code);
        halter_put_le16(p + 2, events[i].time_ref);
        halter_put_le32(p + 4, events[i].data);
    }

    uint8_t *trailer = out + HALTER_PAGE_TRAILER_OFFSET(page_size);
    halter_put_le16(trailer + TRL_SIGNATURE, HALTER_PAGE_SIGNATURE);
    halter_put_le16(trailer + TRL_SEQ_ECHO, hdr->page_sequence);
    halter_put_le32(out + HALTER_PAGE_CRC_OFFSET(page_size),
                    halter_crc32(out, HALTER_PAGE_CRC_OFFSET(page_size)));
    return HALTER_OK;
}

static int all_ff(const uint8_t *p, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if (p[i] != 0xFFu) {
            return 0;
        }
    }
    return 1;
}

halter_status_t halter_page_decode(const uint8_t *page, uint32_t page_size,
                                   halter_page_header_t *hdr, const uint8_t **samples,
                                   size_t *samples_len)
{
    if (page == NULL || hdr == NULL || samples == NULL || samples_len == NULL) {
        return HALTER_ERR_ARG;
    }
    if (!halter_page_size_valid(page_size)) {
        return HALTER_ERR_LENGTH;
    }
    if (all_ff(page, page_size)) {
        return HALTER_ERR_ERASED;
    }

    /* Integrity first: a torn or corrupted page is reported as such. */
    const uint8_t *trailer = page + HALTER_PAGE_TRAILER_OFFSET(page_size);
    uint16_t seq = halter_get_le16(page + OFF_PAGE_SEQ);
    if (halter_get_le16(trailer + TRL_SIGNATURE) != HALTER_PAGE_SIGNATURE ||
        halter_get_le16(trailer + TRL_SEQ_ECHO) != seq) {
        return HALTER_ERR_SIGNATURE;
    }
    if (halter_get_le32(page + HALTER_PAGE_CRC_OFFSET(page_size)) !=
        halter_crc32(page, HALTER_PAGE_CRC_OFFSET(page_size))) {
        return HALTER_ERR_CRC;
    }

    if (halter_get_le16(page + OFF_MAGIC) != HALTER_PAGE_MAGIC ||
        page[OFF_RESERVED_23] != 0u || (page[OFF_MODE] & MODE_RESERVED_MASK) != 0u) {
        return HALTER_ERR_FORMAT;
    }
    if (page[OFF_VERSION] != HALTER_PAGE_VERSION) {
        return HALTER_ERR_UNSUPPORTED;
    }

    halter_page_header_t h;
    memset(&h, 0, sizeof(h));
    h.page_type = page[OFF_TYPE];
    h.lead_mode = (uint8_t)(page[OFF_MODE] & MODE_LEAD_MASK);
    h.encoding = (uint8_t)(page[OFF_MODE] >> MODE_ENCODING_SHIFT);
    h.status = page[OFF_STATUS];
    h.battery_percent = page[OFF_BATTERY];
    h.flash_good_percent = page[OFF_FLASH_GOOD];
    h.page_sequence = seq;
    h.sample_count = halter_get_le16(page + OFF_SAMPLE_COUNT);
    h.session_id = halter_get_le32(page + OFF_SESSION);
    h.epoch_seconds = halter_get_le32(page + OFF_EPOCH_S);
    h.epoch_ms = halter_get_le16(page + OFF_EPOCH_MS);
    h.event_count = page[OFF_EVENT_COUNT];
    h.missed_count = halter_get_le16(page + OFF_MISSED);
    if (h.page_type == HALTER_PAGE_TYPE_ECG) {
        h.accel_x = (int16_t)halter_get_le16(page + OFF_ACCEL_X);
        h.accel_y = (int16_t)halter_get_le16(page + OFF_ACCEL_Y);
        h.accel_z = (int16_t)halter_get_le16(page + OFF_ACCEL_Z);
    } else {
        h.first_event_sequence = halter_get_le32(page + OFF_ACCEL_X);
        if (halter_get_le16(page + OFF_ACCEL_Z) != 0u) {
            return HALTER_ERR_FORMAT;
        }
    }

    size_t payload = 0;
    halter_status_t st = check_header(&h, page_size, &payload);
    if (st != HALTER_OK) {
        return st;
    }

    size_t fill_start = HALTER_PAGE_HEADER_SIZE + payload;
    size_t fill_end = event_offset(page_size, h.event_count, 0);
    if (!all_ff(page + fill_start, fill_end - fill_start)) {
        return HALTER_ERR_FORMAT;
    }

    halter_event_t events[HALTER_PAGE_MAX_EVENTS];
    for (unsigned i = 0; i < h.event_count; i++) {
        read_event(page + event_offset(page_size, h.event_count, i), &events[i]);
    }
    st = check_events(&h, events);
    if (st != HALTER_OK) {
        return st;
    }

    *hdr = h;
    *samples = page + HALTER_PAGE_HEADER_SIZE;
    *samples_len = payload;
    return HALTER_OK;
}

halter_status_t halter_page_get_event(const uint8_t *page, uint32_t page_size,
                                      const halter_page_header_t *hdr, unsigned index,
                                      halter_event_t *ev)
{
    if (page == NULL || hdr == NULL || ev == NULL || !halter_page_size_valid(page_size)) {
        return HALTER_ERR_ARG;
    }
    if (index >= hdr->event_count) {
        return HALTER_ERR_ARG;
    }
    read_event(page + event_offset(page_size, hdr->event_count, index), ev);
    return HALTER_OK;
}

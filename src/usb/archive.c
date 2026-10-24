#include "halter/usb/archive.h"

#include <string.h>

#include "halter/util/crc32.h"
#include "halter/util/le.h"

enum {
    ST_HEADER = 0,
    ST_SEC_MANIFEST,
    ST_MANIFEST,
    ST_SEC_PAGES,
    ST_PAGES,
    ST_SEC_GAPS,
    ST_GAPS,
    ST_SEC_EVENTS,
    ST_EVENTS,
    ST_TRAILER,
    ST_END
};

static const uint16_t k_section_type[HALTER_ARCHIVE_SECTIONS] = {0x0001, 0x0002, 0x0003, 0x0004};

static void put_le64(uint8_t *p, uint64_t v)
{
    halter_put_le32(p, (uint32_t)v);
    halter_put_le32(p + 4, (uint32_t)(v >> 32));
}

/* Build one page record into out; returns its length (0 if the page does not decode). */
static uint32_t page_record(const halter_archive_t *a, const uint8_t *page, uint32_t addr,
                            bool ecc_corrected, uint8_t *out, halter_page_header_t *hdr_out)
{
    halter_page_header_t h;
    const uint8_t *samples = NULL;
    size_t len = 0;
    if (halter_page_decode(page, a->src.page_size, &h, &samples, &len) != HALTER_OK ||
        h.page_type != HALTER_PAGE_TYPE_ECG || h.session_id != a->meta.session_id) {
        return 0;
    }
    memset(out, 0, HALTER_ARCHIVE_PAGE_REC_HDR);
    halter_put_le32(out, addr);
    halter_put_le16(out + 4, h.page_sequence);
    out[6] = (uint8_t)(h.lead_mode | (h.encoding << 4));
    out[7] = h.status;
    out[8] = h.battery_percent;
    out[9] = h.flash_good_percent;
    out[10] = h.event_count;
    out[11] = ecc_corrected ? 1u : 0u;
    halter_put_le32(out + 12, h.session_id);
    halter_put_le32(out + 16, h.epoch_seconds);
    halter_put_le16(out + 20, h.epoch_ms);
    halter_put_le16(out + 22, h.sample_count);
    halter_put_le16(out + 24, h.missed_count);
    halter_put_le16(out + 26, (uint16_t)h.accel_x);
    halter_put_le16(out + 28, (uint16_t)h.accel_y);
    halter_put_le16(out + 30, (uint16_t)h.accel_z);
    memcpy(out + HALTER_ARCHIVE_PAGE_REC_HDR, samples, len);
    uint32_t n = HALTER_ARCHIVE_PAGE_REC_HDR + (uint32_t)len;
    for (unsigned i = 0; i < h.event_count; i++) {
        halter_event_t ev;
        (void)halter_page_get_event(page, a->src.page_size, &h, i, &ev);
        halter_put_le16(out + n, ev.code);
        halter_put_le16(out + n + 2, ev.time_ref);
        halter_put_le32(out + n + 4, ev.data);
        n += HALTER_EVENT_SIZE;
    }
    if (hdr_out != NULL) {
        *hdr_out = h;
    }
    return n;
}

static void section_header(const halter_archive_t *a, unsigned i, uint8_t *out)
{
    halter_put_le16(out, k_section_type[i]);
    halter_put_le16(out + 2, 0);
    halter_put_le32(out + 4, a->sec[i].data_length);
    halter_put_le32(out + 8, a->sec[i].item_count);
    halter_put_le32(out + 12, a->sec[i].crc);
}

static void rewind_stream(halter_archive_t *a)
{
    a->state = ST_HEADER;
    a->pos = 0;
    a->item_len = 0;
    a->item_off = 0;
    a->source_done = false;
    a->prev_seq = 0;
}

/* Produce the next item into a->item. Returns false at the end of the stream. */
static bool next_item(halter_archive_t *a)
{
    for (;;) {
        a->item_len = 0;
        a->item_off = 0;
        switch (a->state) {
        case ST_HEADER: {
            uint8_t *o = a->item;
            memset(o, 0, HALTER_ARCHIVE_HDR_SIZE);
            memcpy(o, "HLAR", 4);
            o[4] = 1;
            o[5] = 0;
            halter_put_le16(o + 6, HALTER_ARCHIVE_HDR_SIZE);
            put_le64(o + 8, a->meta.device_uid);
            halter_put_le32(o + 16, a->meta.session_id);
            memcpy(o + 24, a->meta.archive_id, 16);
            put_le64(o + 40, a->meta.export_utc);
            halter_put_le16(o + 48, HALTER_ARCHIVE_SECTIONS);
            halter_put_le32(o + 60, halter_crc32(o, 60));
            a->item_len = HALTER_ARCHIVE_HDR_SIZE;
            a->state = ST_SEC_MANIFEST;
            return true;
        }
        case ST_SEC_MANIFEST:
            section_header(a, 0, a->item);
            a->item_len = HALTER_ARCHIVE_SECTION_HDR_SIZE;
            a->state = ST_MANIFEST;
            return true;
        case ST_MANIFEST:
            memcpy(a->item, a->manifest, HALTER_ARCHIVE_MANIFEST_SIZE);
            a->item_len = HALTER_ARCHIVE_MANIFEST_SIZE;
            a->state = ST_SEC_PAGES;
            return true;
        case ST_SEC_PAGES:
            section_header(a, 1, a->item);
            a->item_len = HALTER_ARCHIVE_SECTION_HDR_SIZE;
            (void)a->src.rewind(a->src.ctx);
            a->state = ST_PAGES;
            return true;
        case ST_PAGES:
        case ST_GAPS: {
            const uint8_t *page = NULL;
            uint32_t addr = 0;
            uint8_t reason = 0;
            bool ecc = false;
            halter_status_t s = a->src.next_page(a->src.ctx, &page, &addr, &reason, &ecc);
            if (s == HALTER_ERR_ERASED) {
                if (a->state == ST_PAGES) {
                    a->state = ST_SEC_GAPS;
                } else {
                    a->state = ST_SEC_EVENTS;
                }
                continue;
            }
            halter_page_header_t h;
            uint32_t n = 0;
            if (s == HALTER_OK) {
                n = page_record(a, page, addr, ecc, a->item, &h);
                if (n == 0u) {
                    s = HALTER_ERR_FORMAT; /* did not validate here: report as gap */
                    reason = HALTER_GAP_INVALID;
                }
            }
            if (a->state == ST_PAGES) {
                if (s == HALTER_OK) {
                    a->item_len = n;
                    return true;
                }
                continue; /* invalid pages are listed in GAPS */
            }
            /* ST_GAPS */
            if (s == HALTER_OK) {
                a->prev_seq = h.page_sequence;
                continue;
            }
            halter_put_le32(a->item, addr);
            a->item[4] = reason;
            a->item[5] = 0;
            halter_put_le16(a->item + 6, a->prev_seq);
            a->item_len = HALTER_ARCHIVE_GAP_SIZE;
            return true;
        }
        case ST_SEC_GAPS:
            section_header(a, 2, a->item);
            a->item_len = HALTER_ARCHIVE_SECTION_HDR_SIZE;
            (void)a->src.rewind(a->src.ctx);
            a->prev_seq = 0;
            a->state = ST_GAPS;
            return true;
        case ST_SEC_EVENTS:
            section_header(a, 3, a->item);
            a->item_len = HALTER_ARCHIVE_SECTION_HDR_SIZE;
            a->state = ST_EVENTS;
            return true;
        case ST_EVENTS: {
            uint32_t seq, epoch, data;
            uint16_t code;
            if (a->src.next_event(a->src.ctx, &seq, &epoch, &code, &data) != HALTER_OK) {
                a->state = ST_TRAILER;
                continue;
            }
            halter_put_le32(a->item, seq);
            halter_put_le32(a->item + 4, epoch);
            halter_put_le16(a->item + 8, code);
            halter_put_le16(a->item + 10, 0);
            halter_put_le32(a->item + 12, data);
            a->item_len = HALTER_ARCHIVE_EVENT_SIZE;
            return true;
        }
        case ST_TRAILER:
            memcpy(a->item, "HLAE", 4);
            halter_put_le32(a->item + 4, HALTER_ARCHIVE_SECTIONS);
            put_le64(a->item + 8, a->total_length);
            a->item_len = HALTER_ARCHIVE_TRAILER_SIZE;
            a->state = ST_END;
            return true;
        default:
            return false;
        }
    }
}

static void add_section(halter_archive_section_t *s, const uint8_t *data, uint32_t len)
{
    s->crc = halter_crc32_update(s->crc, data, len);
    s->data_length += len;
    s->item_count++;
}

halter_status_t halter_archive_prepare(halter_archive_t *a, const halter_archive_source_t *src,
                                       const halter_archive_meta_t *meta)
{
    if (a == NULL || src == NULL || meta == NULL || !halter_page_size_valid(src->page_size) ||
        src->page_size > 4096u) {
        return HALTER_ERR_ARG;
    }
    memset(a, 0, sizeof(*a));
    a->src = *src;
    a->meta = *meta;
    for (unsigned i = 0; i < HALTER_ARCHIVE_SECTIONS; i++) {
        a->sec[i].crc = HALTER_CRC32_INIT;
    }

    /* Pass A: page and gap sections, manifest values, events section. */
    uint32_t start_epoch = 0, end_epoch = 0, first_addr = 0xFFFFFFFFu, last_addr = 0;
    uint8_t lead = 0, enc = 0;
    uint16_t prev_seq = 0;
    (void)a->src.rewind(a->src.ctx);
    for (;;) {
        const uint8_t *page = NULL;
        uint32_t addr = 0;
        uint8_t reason = 0;
        bool ecc = false;
        halter_status_t s = a->src.next_page(a->src.ctx, &page, &addr, &reason, &ecc);
        if (s == HALTER_ERR_ERASED) {
            break;
        }
        halter_page_header_t h;
        uint32_t n = s == HALTER_OK ? page_record(a, page, addr, ecc, a->item, &h) : 0u;
        if (n == 0u) {
            uint8_t gap[HALTER_ARCHIVE_GAP_SIZE];
            halter_put_le32(gap, addr);
            gap[4] = s == HALTER_OK ? HALTER_GAP_INVALID : reason;
            gap[5] = 0;
            halter_put_le16(gap + 6, prev_seq);
            add_section(&a->sec[2], gap, sizeof(gap));
            a->invalid_pages++;
            continue;
        }
        add_section(&a->sec[1], a->item, n);
        prev_seq = h.page_sequence;
        if (a->page_count == 0u) {
            start_epoch = h.epoch_seconds;
            lead = h.lead_mode;
            enc = h.encoding;
        }
        end_epoch = h.epoch_seconds;
        first_addr = addr < first_addr ? addr : first_addr;
        last_addr = addr > last_addr ? addr : last_addr;
        a->page_count++;
        a->sample_frames += h.sample_count;
        a->missed += h.missed_count;
    }
    for (;;) {
        uint32_t seq, epoch, data;
        uint16_t code;
        if (a->src.next_event(a->src.ctx, &seq, &epoch, &code, &data) != HALTER_OK) {
            break;
        }
        uint8_t ev[HALTER_ARCHIVE_EVENT_SIZE] = {0};
        halter_put_le32(ev, seq);
        halter_put_le32(ev + 4, epoch);
        halter_put_le16(ev + 8, code);
        halter_put_le32(ev + 12, data);
        add_section(&a->sec[3], ev, sizeof(ev));
    }

    uint8_t *m = a->manifest;
    halter_put_le32(m, meta->session_id);
    halter_put_le32(m + 4, start_epoch);
    halter_put_le32(m + 8, end_epoch);
    m[12] = lead;
    m[13] = (uint8_t)halter_page_channels(lead);
    memcpy(m + 14, meta->channel_order, 3);
    m[17] = enc;
    halter_put_le16(m + 18, meta->sample_period_us);
    halter_put_le32(m + 20, a->page_count);
    halter_put_le32(m + 24, a->sample_frames);
    halter_put_le32(m + 28, a->missed);
    halter_put_le32(m + 32, a->invalid_pages);
    halter_put_le16(m + 36, (uint16_t)(a->page_count ? first_addr / 64u : 0u));
    halter_put_le16(m + 38, (uint16_t)(a->page_count ? last_addr / 64u : 0u));
    add_section(&a->sec[0], m, HALTER_ARCHIVE_MANIFEST_SIZE);
    for (unsigned i = 0; i < HALTER_ARCHIVE_SECTIONS; i++) {
        a->sec[i].crc = ~a->sec[i].crc;
    }
    /* Item counts for header-only sections reflect items, not the manifest add. */

    /* Pass B: total length, then SHA-256 over the final bytes. */
    a->total_length = HALTER_ARCHIVE_HDR_SIZE + HALTER_ARCHIVE_TRAILER_SIZE;
    for (unsigned i = 0; i < HALTER_ARCHIVE_SECTIONS; i++) {
        a->total_length += HALTER_ARCHIVE_SECTION_HDR_SIZE + a->sec[i].data_length;
    }
    halter_sha256_t sha;
    halter_sha256_init(&sha);
    rewind_stream(a);
    uint64_t produced = 0;
    while (next_item(a)) {
        halter_sha256_update(&sha, a->item, a->item_len);
        produced += a->item_len;
    }
    halter_sha256_final(&sha, a->sha256);
    if (produced != a->total_length) {
        return HALTER_ERR_UNCERTAIN; /* source changed between passes */
    }
    rewind_stream(a);
    return HALTER_OK;
}

halter_status_t halter_archive_read(halter_archive_t *a, uint64_t offset, uint8_t *out, size_t len,
                                    size_t *got)
{
    if (a == NULL || out == NULL || got == NULL) {
        return HALTER_ERR_ARG;
    }
    *got = 0;
    if (offset >= a->total_length) {
        return offset == a->total_length ? HALTER_OK : HALTER_ERR_ARG;
    }
    if (offset < a->pos) {
        rewind_stream(a); /* backward request: regenerate from the start */
    }
    while (*got < len) {
        if (a->item_off >= a->item_len) {
            a->pos += a->item_len - a->item_off;
            if (!next_item(a)) {
                break;
            }
        }
        uint64_t item_start = a->pos;
        uint64_t item_end = a->pos + (a->item_len - a->item_off);
        uint64_t want = offset + *got;
        if (want >= item_end) {
            a->pos = item_end;
            a->item_off = a->item_len;
            continue;
        }
        uint32_t skip = (uint32_t)(want - item_start);
        a->item_off += skip;
        a->pos += skip;
        size_t n = a->item_len - a->item_off;
        if (n > len - *got) {
            n = len - *got;
        }
        memcpy(out + *got, a->item + a->item_off, n);
        a->item_off += (uint32_t)n;
        a->pos += n;
        *got += n;
    }
    return HALTER_OK;
}

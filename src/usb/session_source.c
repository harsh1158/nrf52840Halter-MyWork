#include "halter/usb/session_source.h"

#include <string.h>

static bool factory_or_unused(const halter_storage_t *st, uint32_t b)
{
    /* Ring and reserve blocks are not ECG blocks; factory-bad blocks were never written. */
    bool bad = (((uint32_t)st->bad[b / 8u] >> (b % 8u)) & 1u) != 0u;
    bool retired = false;
    for (unsigned i = 0; i < st->runtime_bad_count; i++) {
        retired = retired || st->runtime_bad[i] == b;
    }
    return (bad && !retired) || b < st->first_ecg;
}

static bool erased(const uint8_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        if (p[i] != 0xFFu) {
            return false;
        }
    }
    return true;
}

/* Next written ECG page address in allocation order (ECG blocks ascending; the reserve
 * is used last). Returns false at the first erased page. */
static bool next_addr(halter_session_source_t *s, uint32_t *addr)
{
    const uint32_t ppb = s->st->pages_per_block;
    while (s->block < s->st->block_count) {
        if (factory_or_unused(s->st, s->block) || s->index >= ppb) {
            s->block++;
            s->index = 0;
            continue;
        }
        *addr = s->block * ppb + s->index;
        s->index++;
        return true;
    }
    return false;
}

static halter_status_t read(halter_session_source_t *s, uint32_t addr, uint8_t *buf,
                            halter_nand_ecc_t *ecc)
{
    return s->st->nand.ops->read_page(s->st->nand.ctx, addr, buf, ecc);
}

static halter_status_t src_rewind(void *ctx)
{
    halter_session_source_t *s = ctx;
    s->block = s->first_addr / s->st->pages_per_block;
    s->index = s->first_addr % s->st->pages_per_block;
    s->pages_done = s->first_addr > s->last_addr;
    s->ring_slot = 0;
    s->ring_page = 0;
    s->ev_page_loaded = false;
    s->ev_index = 0;
    return HALTER_OK;
}

static halter_status_t src_next_page(void *ctx, const uint8_t **page, uint32_t *addr,
                                     uint8_t *reason, bool *ecc_corrected)
{
    halter_session_source_t *s = ctx;
    for (;;) {
        uint32_t a = 0;
        if (s->pages_done || !next_addr(s, &a) || a > s->last_addr) {
            s->pages_done = true;
            return HALTER_ERR_ERASED;
        }
        halter_nand_ecc_t ecc;
        *addr = a;
        if (read(s, a, s->buf, &ecc) != HALTER_OK || ecc == HALTER_NAND_ECC_UNCORRECTABLE) {
            *reason = HALTER_GAP_ECC;
            return HALTER_ERR_FORMAT;
        }
        if (erased(s->buf, s->st->page_size)) {
            continue; /* consumed-but-erased page inside the range: nothing stored there */
        }
        halter_page_header_t h;
        const uint8_t *smp = NULL;
        size_t len = 0;
        if (halter_page_decode(s->buf, s->st->page_size, &h, &smp, &len) != HALTER_OK) {
            *reason = HALTER_GAP_INVALID;
            return HALTER_ERR_FORMAT;
        }
        if (h.page_type != HALTER_PAGE_TYPE_ECG || h.session_id != s->session_id) {
            continue; /* another session interleaved: not part of this archive */
        }
        *page = s->buf;
        *ecc_corrected = ecc == HALTER_NAND_ECC_CORRECTED;
        return HALTER_OK;
    }
}

static halter_status_t src_next_event(void *ctx, uint32_t *seq, uint32_t *epoch, uint16_t *code,
                                      uint32_t *data)
{
    halter_session_source_t *s = ctx;
    const uint32_t ppb = s->st->pages_per_block;
    for (;;) {
        if (s->ev_page_loaded && s->ev_index < s->ev_hdr.event_count) {
            halter_event_t ev;
            (void)halter_page_get_event(s->ev_buf, s->st->page_size, &s->ev_hdr, s->ev_index, &ev);
            *seq = s->ev_hdr.first_event_sequence + s->ev_index;
            *epoch = s->ev_hdr.epoch_seconds ? s->ev_hdr.epoch_seconds + ev.time_ref : 0u;
            *code = ev.code;
            *data = ev.data;
            s->ev_index++;
            return HALTER_OK;
        }
        s->ev_page_loaded = false;
        if (s->ring_slot >= HALTER_STORAGE_RING_BLOCKS) {
            return HALTER_ERR_ERASED;
        }
        uint32_t addr = (uint32_t)s->st->ring[s->ring_slot] * ppb + s->ring_page;
        if (++s->ring_page >= ppb) {
            s->ring_page = 0;
            s->ring_slot++;
        }
        halter_nand_ecc_t ecc;
        const uint8_t *smp = NULL;
        size_t len = 0;
        if (read(s, addr, s->ev_buf, &ecc) != HALTER_OK || ecc == HALTER_NAND_ECC_UNCORRECTABLE ||
            halter_page_decode(s->ev_buf, s->st->page_size, &s->ev_hdr, &smp, &len) != HALTER_OK ||
            s->ev_hdr.page_type != HALTER_PAGE_TYPE_EVENT || s->ev_hdr.session_id != s->session_id) {
            continue;
        }
        s->ev_page_loaded = true;
        s->ev_index = 0;
    }
}

halter_status_t halter_session_source_init(halter_session_source_t *s, halter_storage_t *st,
                                           uint32_t session_id, halter_archive_source_t *out)
{
    if (s == NULL || st == NULL || out == NULL || !st->mounted || st->page_size > sizeof(s->buf)) {
        return HALTER_ERR_ARG;
    }
    memset(s, 0, sizeof(*s));
    s->st = st;
    s->session_id = session_id;
    s->first_addr = 0xFFFFFFFFu;
    s->last_addr = 0;
    s->block = st->first_ecg;
    uint32_t a = 0;
    /* Range scan: every written ECG page up to the first erased one. */
    while (next_addr(s, &a)) {
        halter_nand_ecc_t ecc;
        if (read(s, a, s->buf, &ecc) != HALTER_OK) {
            continue;
        }
        if (erased(s->buf, st->page_size)) {
            /* End of written data unless this block's later pages are written (consumed page). */
            bool later = false;
            for (uint32_t i = s->index; i < st->pages_per_block && !later; i++) {
                halter_nand_ecc_t e2;
                if (read(s, s->block * st->pages_per_block + i, s->ev_buf, &e2) == HALTER_OK &&
                    !erased(s->ev_buf, st->page_size)) {
                    later = true;
                }
            }
            if (!later) {
                break;
            }
            continue;
        }
        halter_page_header_t h;
        const uint8_t *smp = NULL;
        size_t len = 0;
        if (ecc != HALTER_NAND_ECC_UNCORRECTABLE &&
            halter_page_decode(s->buf, st->page_size, &h, &smp, &len) == HALTER_OK &&
            h.page_type == HALTER_PAGE_TYPE_ECG && h.session_id == session_id) {
            s->first_addr = a < s->first_addr ? a : s->first_addr;
            s->last_addr = a > s->last_addr ? a : s->last_addr;
        }
    }
    out->ctx = s;
    out->page_size = st->page_size;
    out->rewind = src_rewind;
    out->next_page = src_next_page;
    out->next_event = src_next_event;
    (void)src_rewind(s);
    return s->first_addr <= s->last_addr ? HALTER_OK : HALTER_ERR_ERASED;
}

halter_status_t halter_session_source_init_range(halter_session_source_t *s, halter_storage_t *st,
                                                 uint32_t session_id, uint32_t first_page,
                                                 uint32_t last_page, halter_archive_source_t *out)
{
    if (s == NULL || st == NULL || out == NULL || !st->mounted || st->page_size > sizeof(s->buf) ||
        first_page > last_page || last_page >= st->block_count * st->pages_per_block) {
        return HALTER_ERR_ARG;
    }
    memset(s, 0, sizeof(*s));
    s->st = st;
    s->session_id = session_id;
    s->first_addr = first_page;
    s->last_addr = last_page;
    out->ctx = s;
    out->page_size = st->page_size;
    out->rewind = src_rewind;
    out->next_page = src_next_page;
    out->next_event = src_next_event;
    return src_rewind(s);
}

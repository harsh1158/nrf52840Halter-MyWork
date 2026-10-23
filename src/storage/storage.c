#include "halter/storage/storage.h"

#include <string.h>

#include "halter/util/le.h"

#define NONE HALTER_STORAGE_NO_BLOCK
#define FORMAT_RECORD_LEN 22u
#define CHECKPOINT_LEN 28u
#define CHECKPOINT_VERSION 1u
#define CP_FLAG_RECORDING 0x01u

/* ---- bitmaps: factory bad is kept separately so retired blocks stay readable ---- */

static bool bit_get(const uint8_t *map, uint32_t block)
{
    return ((uint32_t)map[block / 8u] >> (block % 8u)) & 1u;
}

static void bit_set(uint8_t *map, uint32_t block)
{
    map[block / 8u] = (uint8_t)(map[block / 8u] | (1u << (block % 8u)));
}

static bool is_runtime_bad(const halter_storage_t *st, uint32_t block)
{
    for (unsigned i = 0; i < st->runtime_bad_count; i++) {
        if (st->runtime_bad[i] == block) {
            return true;
        }
    }
    return false;
}

static bool is_factory_bad(const halter_storage_t *st, uint32_t block)
{
    return bit_get(st->bad, block) && !is_runtime_bad(st, block);
}

static bool writable(const halter_storage_t *st, uint32_t block)
{
    return !bit_get(st->bad, block);
}

static bool is_reserve(const halter_storage_t *st, uint32_t block)
{
    return block == st->reserve[0] || block == st->reserve[1];
}

/*
 * ECG allocation order: ECG blocks ascending, then reserve[0], reserve[1].
 * include_retired: also visit runtime-bad blocks (recovery reads them; writes never do).
 */
static uint16_t next_ecg_block(const halter_storage_t *st, uint32_t block, bool include_retired)
{
    if (block == st->reserve[1]) {
        return NONE;
    }
    if (block == st->reserve[0]) {
        uint32_t r = st->reserve[1];
        return (include_retired ? !is_factory_bad(st, r) : writable(st, r)) ? (uint16_t)r : NONE;
    }
    for (uint32_t b = block + 1u; b < st->block_count; b++) {
        if (include_retired ? !is_factory_bad(st, b) : writable(st, b)) {
            return (uint16_t)b;
        }
    }
    for (unsigned i = 0; i < HALTER_STORAGE_RESERVE_BLOCKS; i++) {
        uint32_t r = st->reserve[i];
        if (include_retired ? !is_factory_bad(st, r) : writable(st, r)) {
            return (uint16_t)r;
        }
    }
    return NONE;
}

/* First ECG block in allocation order at or after first_ecg. */
static uint16_t first_ecg_block(const halter_storage_t *st, bool include_retired)
{
    uint32_t b = st->first_ecg;
    if (include_retired ? !is_factory_bad(st, b) : writable(st, b)) {
        return (uint16_t)b;
    }
    return next_ecg_block(st, b, include_retired);
}

/* ---- device helpers ---- */

static uint32_t page_addr(const halter_storage_t *st, uint32_t block, uint32_t index)
{
    return block * st->pages_per_block + index;
}

static bool buf_erased(const uint8_t *p, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++) {
        if (p[i] != 0xFFu) {
            return false;
        }
    }
    return true;
}

/* Read a page into rbuf. *erased is true only for a clean all-0xFF read. */
static halter_status_t read_page(halter_storage_t *st, uint32_t page, halter_nand_ecc_t *ecc,
                                 bool *erased)
{
    halter_status_t s = st->nand.ops->read_page(st->nand.ctx, page, st->rbuf, ecc);
    if (s != HALTER_OK) {
        return s;
    }
    *erased = *ecc != HALTER_NAND_ECC_UNCORRECTABLE && buf_erased(st->rbuf, st->page_size);
    return HALTER_OK;
}

/* A block counts as used if it is retired or either of its first two pages is not erased
 * (one consumed page at index 0 may legitimately stay erased). */
static halter_status_t block_used(halter_storage_t *st, uint32_t block, bool *used)
{
    if (is_runtime_bad(st, block)) {
        *used = true;
        return HALTER_OK;
    }
    for (uint32_t i = 0; i < 2u && i < st->pages_per_block; i++) {
        halter_nand_ecc_t ecc;
        bool erased;
        halter_status_t s = read_page(st, page_addr(st, block, i), &ecc, &erased);
        if (s != HALTER_OK) {
            return s;
        }
        if (!erased) {
            *used = true;
            return HALTER_OK;
        }
    }
    *used = false;
    return HALTER_OK;
}

/* ---- persistent metadata ---- */

static halter_status_t kv_result(halter_status_t s)
{
    /* Any failed metadata write is treated as possible power loss. */
    return s == HALTER_OK ? HALTER_OK : HALTER_ERR_UNCERTAIN;
}

static halter_status_t save_checkpoint(halter_storage_t *st)
{
    uint8_t b[CHECKPOINT_LEN];
    memset(b, 0, sizeof(b));
    b[0] = CHECKPOINT_VERSION;
    b[1] = st->recording ? CP_FLAG_RECORDING : 0u;
    halter_put_le16(b + 2, st->ecg_block);
    b[4] = st->ring_slot;
    halter_put_le16(b + 6, st->page_sequence);
    halter_put_le32(b + 8, st->next_event_sequence);
    memcpy(b + 12, st->app_state, HALTER_STORAGE_APP_STATE_SIZE);
    st->ecg_closes_since_checkpoint = 0;
    st->stats.checkpoints++;
    return kv_result(st->kv.ops->write(st->kv.ctx, HALTER_KV_KEY_CHECKPOINT, b, sizeof(b)));
}

static halter_status_t save_runtime_bad(halter_storage_t *st)
{
    uint8_t b[2u + 2u * HALTER_STORAGE_MAX_RUNTIME_BAD];
    halter_put_le16(b, st->runtime_bad_count);
    for (unsigned i = 0; i < st->runtime_bad_count; i++) {
        halter_put_le16(b + 2u + 2u * i, st->runtime_bad[i]);
    }
    return kv_result(st->kv.ops->write(st->kv.ctx, HALTER_KV_KEY_RUNTIME_BAD, b,
                                       2u + 2u * (size_t)st->runtime_bad_count));
}

static halter_status_t save_format(halter_storage_t *st)
{
    uint8_t b[FORMAT_RECORD_LEN];
    memset(b, 0, sizeof(b));
    b[0] = HALTER_STORAGE_LAYOUT_VERSION;
    halter_put_le32(b + 2, st->page_size);
    halter_put_le16(b + 6, (uint16_t)st->pages_per_block);
    halter_put_le16(b + 8, (uint16_t)st->block_count);
    for (unsigned i = 0; i < HALTER_STORAGE_RING_BLOCKS; i++) {
        halter_put_le16(b + 10u + 2u * i, st->ring[i]);
    }
    for (unsigned i = 0; i < HALTER_STORAGE_RESERVE_BLOCKS; i++) {
        halter_put_le16(b + 18u + 2u * i, st->reserve[i]);
    }
    return kv_result(st->kv.ops->write(st->kv.ctx, HALTER_KV_KEY_FORMAT, b, sizeof(b)));
}

/* Mark a block retired (runtime bad): never written again, still read by recovery. */
static halter_status_t retire_block(halter_storage_t *st, uint32_t block)
{
    if (is_runtime_bad(st, block)) {
        return HALTER_OK;
    }
    if (st->runtime_bad_count >= HALTER_STORAGE_MAX_RUNTIME_BAD) {
        st->fault = true;
        return HALTER_ERR_FULL;
    }
    st->runtime_bad[st->runtime_bad_count++] = (uint16_t)block;
    bit_set(st->bad, block);
    st->stats.blocks_retired++;
    return save_runtime_bad(st);
}

/* ---- layout ---- */

static halter_status_t scan_factory_bad(halter_storage_t *st)
{
    memset(st->bad, 0, sizeof(st->bad));
    for (uint32_t b = 0; b < st->block_count; b++) {
        bool bad = false;
        halter_status_t s = st->nand.ops->is_factory_bad(st->nand.ctx, b, &bad);
        if (s != HALTER_OK) {
            return s;
        }
        if (bad) {
            bit_set(st->bad, b);
        }
    }
    return HALTER_OK;
}

/* Deterministic from factory-bad blocks only, so it can be rebuilt if metadata is lost. */
static halter_status_t derive_layout(halter_storage_t *st)
{
    uint16_t good[HALTER_STORAGE_RING_BLOCKS + HALTER_STORAGE_RESERVE_BLOCKS + 1u];
    unsigned n = 0;
    for (uint32_t b = 0; b < st->block_count && n < sizeof(good) / sizeof(good[0]); b++) {
        if (!bit_get(st->bad, b)) {
            good[n++] = (uint16_t)b;
        }
    }
    if (n < sizeof(good) / sizeof(good[0])) {
        return HALTER_ERR_FULL;
    }
    for (unsigned i = 0; i < HALTER_STORAGE_RING_BLOCKS; i++) {
        st->ring[i] = good[i];
    }
    for (unsigned i = 0; i < HALTER_STORAGE_RESERVE_BLOCKS; i++) {
        st->reserve[i] = good[HALTER_STORAGE_RING_BLOCKS + i];
    }
    st->first_ecg = good[HALTER_STORAGE_RING_BLOCKS + HALTER_STORAGE_RESERVE_BLOCKS];
    return HALTER_OK;
}

static void apply_runtime_bad(halter_storage_t *st)
{
    for (unsigned i = 0; i < st->runtime_bad_count; i++) {
        bit_set(st->bad, st->runtime_bad[i]);
    }
}

/* ---- public API ---- */

halter_status_t halter_storage_init(halter_storage_t *st, halter_nand_t nand, halter_kv_t kv)
{
    if (st == NULL || nand.ops == NULL || kv.ops == NULL ||
        !halter_nand_geometry_valid(&nand.geometry) ||
        nand.geometry.page_size > HALTER_STORAGE_MAX_PAGE_SIZE ||
        nand.geometry.block_count > HALTER_STORAGE_MAX_BLOCKS) {
        return HALTER_ERR_ARG;
    }
    memset(st, 0, sizeof(*st));
    st->nand = nand;
    st->kv = kv;
    st->page_size = nand.geometry.page_size;
    st->pages_per_block = nand.geometry.pages_per_block;
    st->block_count = nand.geometry.block_count;
    st->ecg_block = NONE;
    return HALTER_OK;
}

static halter_status_t read_format_record(halter_storage_t *st, bool *present)
{
    uint8_t b[FORMAT_RECORD_LEN];
    size_t len = 0;
    halter_status_t s = st->kv.ops->read(st->kv.ctx, HALTER_KV_KEY_FORMAT, b, sizeof(b), &len);
    if (s == HALTER_ERR_ERASED) {
        *present = false;
        return HALTER_OK;
    }
    if (s != HALTER_OK) {
        return s;
    }
    *present = true;
    if (len != FORMAT_RECORD_LEN || b[0] != HALTER_STORAGE_LAYOUT_VERSION ||
        halter_get_le32(b + 2) != st->page_size ||
        halter_get_le16(b + 6) != st->pages_per_block ||
        halter_get_le16(b + 8) != st->block_count) {
        return HALTER_ERR_FORMAT; /* different NAND or layout: never write it */
    }
    for (unsigned i = 0; i < HALTER_STORAGE_RING_BLOCKS; i++) {
        st->ring[i] = halter_get_le16(b + 10u + 2u * i);
    }
    for (unsigned i = 0; i < HALTER_STORAGE_RESERVE_BLOCKS; i++) {
        st->reserve[i] = halter_get_le16(b + 18u + 2u * i);
    }
    /* first_ecg is the next good block after the last reserve block. */
    st->first_ecg = NONE;
    for (uint32_t blk = (uint32_t)st->reserve[1] + 1u; blk < st->block_count; blk++) {
        if (!bit_get(st->bad, blk)) {
            st->first_ecg = (uint16_t)blk;
            break;
        }
    }
    return st->first_ecg == NONE ? HALTER_ERR_FORMAT : HALTER_OK;
}

halter_status_t halter_storage_format(halter_storage_t *st)
{
    if (st == NULL) {
        return HALTER_ERR_ARG;
    }
    halter_status_t s = scan_factory_bad(st);
    if (s != HALTER_OK) {
        return s;
    }
    bool present = false;
    s = read_format_record(st, &present);
    if (s != HALTER_OK || present) {
        return present ? HALTER_ERR_STATE : s; /* never reformat a formatted device here */
    }
    s = derive_layout(st);
    if (s != HALTER_OK) {
        return s;
    }
    st->runtime_bad_count = 0;
    for (uint32_t b = 0; b < st->block_count; b++) {
        if (bit_get(st->bad, b)) {
            continue;
        }
        s = st->nand.ops->erase_block(st->nand.ctx, b);
        if (s == HALTER_ERR_IO) {
            st->runtime_bad[st->runtime_bad_count++] = (uint16_t)b;
            if (st->runtime_bad_count >= HALTER_STORAGE_MAX_RUNTIME_BAD) {
                return HALTER_ERR_FULL;
            }
        } else if (s != HALTER_OK) {
            return s;
        }
    }
    apply_runtime_bad(st);

    if ((s = save_runtime_bad(st)) != HALTER_OK || (s = save_format(st)) != HALTER_OK) {
        return s;
    }
    st->ecg_block = first_ecg_block(st, false);
    st->ecg_index = 0;
    st->ecg_full = st->ecg_block == NONE || is_reserve(st, st->ecg_block);
    st->ring_slot = 0;
    st->ring_index = 0;
    st->page_sequence = 0;
    st->next_event_sequence = 0;
    st->recording = false;
    s = save_checkpoint(st);
    st->mounted = s == HALTER_OK;
    return s;
}

/* Sequence a is ahead of b (modulo 2^16). */
static bool seq_ahead(uint16_t a, uint16_t b)
{
    uint16_t d = (uint16_t)(a - b);
    return d != 0u && d < 0x8000u;
}

/* Scan one block: classify pages, track last non-erased index and last valid page. */
typedef struct {
    int32_t last_used;      /* index of last non-erased page, -1 if none */
    bool have_valid;
    uint16_t last_seq;
    uint32_t last_crc;
    halter_page_header_t last_hdr;
} block_scan_t;

static halter_status_t scan_block(halter_storage_t *st, uint32_t block, uint8_t want_type,
                                  block_scan_t *bs, halter_storage_recovery_t *rep)
{
    bs->last_used = -1;
    for (uint32_t i = 0; i < st->pages_per_block; i++) {
        halter_nand_ecc_t ecc;
        bool erased;
        halter_status_t s = read_page(st, page_addr(st, block, i), &ecc, &erased);
        if (s != HALTER_OK) {
            return s;
        }
        rep->pages_scanned++;
        if (erased) {
            continue;
        }
        bs->last_used = (int32_t)i;
        halter_page_header_t h;
        const uint8_t *samples = NULL;
        size_t len = 0;
        if (ecc == HALTER_NAND_ECC_UNCORRECTABLE ||
            halter_page_decode(st->rbuf, st->page_size, &h, &samples, &len) != HALTER_OK ||
            h.page_type != want_type) {
            rep->pages_invalid++;
            continue;
        }
        uint32_t crc = halter_get_le32(st->rbuf + HALTER_PAGE_CRC_OFFSET(st->page_size));
        if (bs->have_valid && h.page_sequence == bs->last_seq && crc == bs->last_crc) {
            rep->pages_duplicate++;
            continue;
        }
        rep->pages_valid++;
        bs->have_valid = true;
        bs->last_seq = h.page_sequence;
        bs->last_crc = crc;
        bs->last_hdr = h;
    }
    return HALTER_OK;
}

static halter_status_t recover_ecg(halter_storage_t *st, uint16_t start, block_scan_t *bs,
                                   halter_storage_recovery_t *rep)
{
    uint32_t b = start;
    for (;;) {
        halter_status_t s = scan_block(st, b, HALTER_PAGE_TYPE_ECG, bs, rep);
        if (s != HALTER_OK) {
            return s;
        }
        uint16_t next = next_ecg_block(st, b, true);
        bool next_used = false;
        if (next != NONE && (s = block_used(st, next, &next_used)) != HALTER_OK) {
            return s;
        }
        if (next_used) {
            b = next;
            continue;
        }
        /* Resume after the last used page of this block, or in the next writable block. */
        uint32_t resume = (uint32_t)(bs->last_used + 1);
        if (writable(st, b) && resume < st->pages_per_block) {
            st->ecg_block = (uint16_t)b;
            st->ecg_index = resume;
        } else {
            st->ecg_block = next_ecg_block(st, b, false);
            st->ecg_index = 0;
        }
        return HALTER_OK;
    }
}

/* Find the last used ECG block in allocation order (used when no checkpoint exists). */
static halter_status_t find_last_used_ecg(halter_storage_t *st, uint16_t *out)
{
    uint16_t b = first_ecg_block(st, true);
    uint16_t last = b;
    while (b != NONE) {
        bool used = false;
        halter_status_t s = block_used(st, b, &used);
        if (s != HALTER_OK) {
            return s;
        }
        if (!used) {
            break;
        }
        last = b;
        b = next_ecg_block(st, b, true);
    }
    *out = last;
    return HALTER_OK;
}

/* Scan all ring blocks; the current slot holds the valid page with the highest event sequence. */
static halter_status_t recover_ring(halter_storage_t *st, block_scan_t *best,
                                    halter_storage_recovery_t *rep)
{
    bool found = false;
    uint32_t best_seq = 0;
    uint8_t best_slot = 0;
    int32_t best_last_used = -1;
    int32_t slot0_last_used = -1;
    for (uint8_t slot = 0; slot < HALTER_STORAGE_RING_BLOCKS; slot++) {
        if (is_factory_bad(st, st->ring[slot])) {
            continue;
        }
        block_scan_t bs;
        memset(&bs, 0, sizeof(bs));
        halter_status_t s = scan_block(st, st->ring[slot], HALTER_PAGE_TYPE_EVENT, &bs, rep);
        if (s != HALTER_OK) {
            return s;
        }
        if (slot == 0u) {
            slot0_last_used = bs.last_used;
        }
        if (bs.have_valid && (!found || bs.last_hdr.first_event_sequence >= best_seq)) {
            found = true;
            best_seq = bs.last_hdr.first_event_sequence;
            best_slot = slot;
            best_last_used = bs.last_used;
            *best = bs;
        }
    }
    st->ring_slot = found ? best_slot : 0u;
    st->ring_index = (uint32_t)((found ? best_last_used : slot0_last_used) + 1);
    if (found) {
        uint32_t next = best->last_hdr.first_event_sequence + best->last_hdr.event_count;
        if (next > st->next_event_sequence) {
            st->next_event_sequence = next;
        }
    }
    return HALTER_OK;
}

halter_status_t halter_storage_mount(halter_storage_t *st, halter_storage_recovery_t *report)
{
    if (st == NULL) {
        return HALTER_ERR_ARG;
    }
    halter_storage_recovery_t rep;
    memset(&rep, 0, sizeof(rep));
    st->mounted = false;
    st->fault = false;
    st->ecg_full = false;

    halter_status_t s = scan_factory_bad(st);
    if (s != HALTER_OK) {
        return s;
    }

    /* Runtime-bad list. */
    uint8_t b[2u + 2u * HALTER_STORAGE_MAX_RUNTIME_BAD];
    size_t len = 0;
    st->runtime_bad_count = 0;
    s = st->kv.ops->read(st->kv.ctx, HALTER_KV_KEY_RUNTIME_BAD, b, sizeof(b), &len);
    if (s == HALTER_OK && len >= 2u) {
        uint16_t n = halter_get_le16(b);
        if (n <= HALTER_STORAGE_MAX_RUNTIME_BAD && len == 2u + 2u * (size_t)n) {
            for (unsigned i = 0; i < n; i++) {
                uint16_t blk = halter_get_le16(b + 2u + 2u * i);
                if (blk < st->block_count) {
                    st->runtime_bad[st->runtime_bad_count++] = blk;
                }
            }
        }
    } else if (s == HALTER_ERR_ERASED) {
        rep.metadata_rebuilt = true;
    } else {
        return s;
    }

    bool present = false;
    s = read_format_record(st, &present);
    if (s != HALTER_OK) {
        return s;
    }
    if (!present) {
        if ((s = derive_layout(st)) != HALTER_OK) {
            return s;
        }
        /* Unformatted if no ring or ECG block holds anything. */
        bool used = false;
        for (unsigned i = 0; i < HALTER_STORAGE_RING_BLOCKS && !used; i++) {
            if ((s = block_used(st, st->ring[i], &used)) != HALTER_OK) {
                return s;
            }
        }
        if (!used && (s = block_used(st, st->first_ecg, &used)) != HALTER_OK) {
            return s;
        }
        if (!used) {
            return HALTER_ERR_ERASED;
        }
        rep.metadata_rebuilt = true;
    }
    apply_runtime_bad(st);

    /* Checkpoint. */
    uint8_t cp[CHECKPOINT_LEN];
    bool have_cp = false;
    uint16_t cp_seq = 0;
    uint16_t start = NONE;
    s = st->kv.ops->read(st->kv.ctx, HALTER_KV_KEY_CHECKPOINT, cp, sizeof(cp), &len);
    if (s == HALTER_OK && len == CHECKPOINT_LEN && cp[0] == CHECKPOINT_VERSION) {
        have_cp = true;
        st->recording = (cp[1] & CP_FLAG_RECORDING) != 0u;
        start = halter_get_le16(cp + 2);
        cp_seq = halter_get_le16(cp + 6);
        st->next_event_sequence = halter_get_le32(cp + 8);
        memcpy(st->app_state, cp + 12, HALTER_STORAGE_APP_STATE_SIZE);
        if (start != NONE && (start >= st->block_count || is_factory_bad(st, start))) {
            start = NONE;
        }
    } else if (s == HALTER_OK || s == HALTER_ERR_ERASED || s == HALTER_ERR_LENGTH) {
        rep.metadata_rebuilt = true;
        st->recording = false;
        st->next_event_sequence = 0;
        memset(st->app_state, 0, sizeof(st->app_state));
    } else {
        return s;
    }
    if (start == NONE) {
        if ((s = find_last_used_ecg(st, &start)) != HALTER_OK) {
            return s;
        }
    }

    block_scan_t ecg;
    memset(&ecg, 0, sizeof(ecg));
    if (start != NONE && (s = recover_ecg(st, start, &ecg, &rep)) != HALTER_OK) {
        return s;
    }
    if (start == NONE) {
        st->ecg_block = NONE;
    }
    /* A cursor in the reserve means the ECG region is full (reserve is for safe stop). */
    st->ecg_full = st->ecg_block == NONE || is_reserve(st, st->ecg_block);

    block_scan_t ring;
    memset(&ring, 0, sizeof(ring));
    if ((s = recover_ring(st, &ring, &rep)) != HALTER_OK) {
        return s;
    }

    /* Next page sequence: the most advanced of checkpoint, last ECG page, last ring page. */
    uint16_t next = cp_seq;
    bool any = have_cp;
    if (ecg.have_valid) {
        uint16_t c = (uint16_t)(ecg.last_seq + 1u);
        if (!any || seq_ahead(c, next)) {
            next = c;
        }
        any = true;
    }
    if (ring.have_valid) {
        uint16_t c = (uint16_t)(ring.last_seq + 1u);
        if (!any || seq_ahead(c, next)) {
            next = c;
        }
    }
    st->page_sequence = next;
    st->block_fails = 0;
    st->ring_block_fails = 0;

    if (rep.metadata_rebuilt) {
        if (!present && (s = save_format(st)) != HALTER_OK) {
            return s;
        }
        if ((s = save_runtime_bad(st)) != HALTER_OK) {
            return s;
        }
    }
    s = save_checkpoint(st);
    if (s != HALTER_OK) {
        return s;
    }
    st->mounted = true;
    if (report != NULL) {
        *report = rep;
    }
    return HALTER_OK;
}

/* Move the ECG cursor to the next writable block. */
static halter_status_t advance_ecg(halter_storage_t *st, bool allow_reserve)
{
    uint16_t next = st->ecg_block == NONE ? NONE : next_ecg_block(st, st->ecg_block, false);
    if (next == NONE || (is_reserve(st, next) && !allow_reserve)) {
        st->ecg_full = true;
        return HALTER_ERR_FULL;
    }
    st->ecg_block = next;
    st->ecg_index = 0;
    st->block_fails = 0;
    if (++st->ecg_closes_since_checkpoint >= HALTER_STORAGE_CHECKPOINT_INTERVAL) {
        return save_checkpoint(st);
    }
    return HALTER_OK;
}

/* Move the ring cursor to the next slot, erasing the oldest block only when not recording. */
static halter_status_t advance_ring(halter_storage_t *st)
{
    for (unsigned tries = 0; tries < HALTER_STORAGE_RING_BLOCKS; tries++) {
        uint8_t slot = (uint8_t)((st->ring_slot + 1u) % HALTER_STORAGE_RING_BLOCKS);
        uint32_t blk = st->ring[slot];
        st->ring_slot = slot;
        st->ring_index = 0;
        st->ring_block_fails = 0;
        if (!writable(st, blk)) {
            continue;
        }
        bool used = false;
        halter_status_t s = block_used(st, blk, &used);
        if (s != HALTER_OK) {
            return s;
        }
        if (!used) {
            return HALTER_OK;
        }
        if (st->recording) {
            /* Ring full: events remain in ECG pages; never erase during acquisition. */
            st->ring_index = st->pages_per_block;
            return HALTER_ERR_FULL;
        }
        s = st->nand.ops->erase_block(st->nand.ctx, blk);
        if (s == HALTER_OK) {
            return HALTER_OK;
        }
        if (s != HALTER_ERR_IO) {
            return HALTER_ERR_UNCERTAIN;
        }
        if ((s = retire_block(st, blk)) != HALTER_OK) {
            return s;
        }
    }
    return HALTER_ERR_FULL;
}

halter_status_t halter_storage_write(halter_storage_t *st, halter_page_header_t *hdr,
                                     const uint8_t *samples, size_t samples_len,
                                     const halter_event_t *events, bool allow_reserve)
{
    if (st == NULL || hdr == NULL) {
        return HALTER_ERR_ARG;
    }
    if (!st->mounted || st->fault) {
        return HALTER_ERR_STATE;
    }
    const bool is_ecg = hdr->page_type == HALTER_PAGE_TYPE_ECG;
    if (!is_ecg && hdr->page_type != HALTER_PAGE_TYPE_EVENT) {
        return HALTER_ERR_ARG;
    }

    hdr->page_sequence = st->page_sequence;
    if (!is_ecg) {
        hdr->first_event_sequence = st->next_event_sequence;
    }
    halter_status_t s = halter_page_encode(hdr, samples, samples_len, events, st->wbuf,
                                           st->page_size);
    if (s != HALTER_OK) {
        return s;
    }

    for (unsigned attempt = 0; attempt < HALTER_STORAGE_MAX_ATTEMPTS; attempt++) {
        /* Position the cursor on a programmable page. */
        if (is_ecg) {
            if (st->ecg_block == NONE) {
                st->ecg_full = true;
                return HALTER_ERR_FULL;
            }
            if (is_reserve(st, st->ecg_block) && !allow_reserve) {
                st->ecg_full = true;
                return HALTER_ERR_FULL;
            }
            if (st->ecg_index >= st->pages_per_block &&
                (s = advance_ecg(st, allow_reserve)) != HALTER_OK) {
                return s;
            }
        } else if (st->ring_index >= st->pages_per_block ||
                   !writable(st, st->ring[st->ring_slot])) {
            if ((s = advance_ring(st)) != HALTER_OK) {
                return s;
            }
        }
        uint32_t block = is_ecg ? st->ecg_block : st->ring[st->ring_slot];
        uint32_t *index = is_ecg ? &st->ecg_index : &st->ring_index;
        uint8_t *fails = is_ecg ? &st->block_fails : &st->ring_block_fails;
        uint32_t page = page_addr(st, block, *index);

        s = st->nand.ops->program_page(st->nand.ctx, page, st->wbuf);
        if (s == HALTER_ERR_STATE || s == HALTER_ERR_ARG) {
            st->fault = true; /* rule violation or device off: stop writing */
            return HALTER_ERR_STATE;
        }

        /* Verify by read-back, including after an uncertain (timed-out) program. */
        bool good = false;
        if (s == HALTER_OK || s == HALTER_ERR_UNCERTAIN) {
            halter_nand_ecc_t ecc;
            bool erased;
            halter_status_t r = read_page(st, page, &ecc, &erased);
            if (r != HALTER_OK) {
                return HALTER_ERR_UNCERTAIN; /* device lost: caller treats as reset */
            }
            good = ecc != HALTER_NAND_ECC_UNCORRECTABLE &&
                   memcmp(st->rbuf, st->wbuf, st->page_size) == 0;
            if (good && ecc == HALTER_NAND_ECC_CORRECTED) {
                st->stats.ecc_corrected++;
            }
        }
        (*index)++;
        if (good) {
            st->last_page = page;
            st->page_sequence++;
            if (!is_ecg) {
                st->next_event_sequence += hdr->event_count;
            }
            st->stats.pages_written++;
            return HALTER_OK;
        }

        /* Page consumed: never reprogrammed. Retire the block after repeated failures. */
        st->stats.pages_consumed++;
        if (++(*fails) >= HALTER_STORAGE_BLOCK_FAIL_LIMIT) {
            if ((s = retire_block(st, block)) != HALTER_OK) {
                return s;
            }
            *index = st->pages_per_block; /* force advance */
        }
    }
    st->fault = true;
    return HALTER_ERR_IO;
}

halter_status_t halter_storage_set_recording(halter_storage_t *st, bool recording)
{
    if (st == NULL || !st->mounted) {
        return HALTER_ERR_STATE;
    }
    st->recording = recording;
    return save_checkpoint(st);
}

halter_status_t halter_storage_checkpoint(halter_storage_t *st,
                                          const uint8_t app_state[HALTER_STORAGE_APP_STATE_SIZE])
{
    if (st == NULL || app_state == NULL || !st->mounted) {
        return HALTER_ERR_STATE;
    }
    memcpy(st->app_state, app_state, HALTER_STORAGE_APP_STATE_SIZE);
    return save_checkpoint(st);
}

uint32_t halter_storage_ecg_blocks_free(const halter_storage_t *st)
{
    if (st == NULL || st->ecg_block == NONE || st->ecg_full) {
        return 0;
    }
    uint32_t n = 0;
    uint16_t b = st->ecg_block;
    while ((b = next_ecg_block(st, b, false)) != NONE && !is_reserve(st, b)) {
        n++;
    }
    return n;
}

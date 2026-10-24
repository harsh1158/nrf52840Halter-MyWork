/*
 * USB export archive v1 (USB ICD v0.2 draft s4, D-9 period field): a deterministic
 * byte stream, independent of the NAND page layout.
 *
 *   header (64) | MANIFEST | ECG_PAGES | GAPS | EVENTS | trailer (16)
 *   each section: header (type u16, flags u16, data_length u32, item_count u32,
 *                 data_crc32 u32) then data
 *
 * Only pages that pass every validity rule are exported as page records; invalid
 * pages inside the session become GAPS entries. Samples are never invented.
 */
#ifndef HALTER_ARCHIVE_H
#define HALTER_ARCHIVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "halter/common/halter_status.h"
#include "halter/flash/page.h"
#include "halter/util/sha256.h"

#define HALTER_ARCHIVE_HDR_SIZE 64u
#define HALTER_ARCHIVE_SECTION_HDR_SIZE 16u
#define HALTER_ARCHIVE_MANIFEST_SIZE 40u
#define HALTER_ARCHIVE_PAGE_REC_HDR 36u
#define HALTER_ARCHIVE_GAP_SIZE 8u
#define HALTER_ARCHIVE_EVENT_SIZE 16u
#define HALTER_ARCHIVE_TRAILER_SIZE 16u
#define HALTER_ARCHIVE_SECTIONS 4u
#define HALTER_ARCHIVE_ITEM_MAX (HALTER_ARCHIVE_PAGE_REC_HDR + 4096u)

/* Gap reasons (USB ICD v0.2 s4.5). */
#define HALTER_GAP_ECC 1u
#define HALTER_GAP_INVALID 2u

/*
 * Session data source. Calls are in order; rewind restarts the sequence.
 * next_page: HALTER_OK with a page buffer (validated again by the archive),
 *            HALTER_ERR_FORMAT for an unreadable/invalid page inside the session
 *            (*reason = HALTER_GAP_*), HALTER_ERR_ERASED at the end.
 * next_event: HALTER_OK with one event, HALTER_ERR_ERASED at the end.
 */
typedef struct {
    void *ctx;
    uint32_t page_size;
    halter_status_t (*rewind)(void *ctx);
    halter_status_t (*next_page)(void *ctx, const uint8_t **page, uint32_t *addr, uint8_t *reason,
                                 bool *ecc_corrected);
    halter_status_t (*next_event)(void *ctx, uint32_t *seq, uint32_t *epoch, uint16_t *code,
                                  uint32_t *data);
} halter_archive_source_t;

typedef struct {
    uint64_t device_uid;
    uint32_t session_id;
    uint8_t archive_id[16];
    uint64_t export_utc;
    uint8_t channel_order[3];
    uint16_t sample_period_us; /* D-9 */
} halter_archive_meta_t;

typedef struct {
    uint32_t data_length;
    uint32_t item_count;
    uint32_t crc;
} halter_archive_section_t;

typedef struct {
    halter_archive_source_t src;
    halter_archive_meta_t meta;
    /* Results of prepare. */
    halter_archive_section_t sec[HALTER_ARCHIVE_SECTIONS];
    uint8_t manifest[HALTER_ARCHIVE_MANIFEST_SIZE];
    uint64_t total_length;
    uint8_t sha256[HALTER_SHA256_SIZE];
    uint32_t page_count, invalid_pages, sample_frames, missed;
    /* Stream cursor. */
    int state;
    bool source_done;
    uint16_t prev_seq;
    uint64_t pos;          /* stream offset of item[item_off] */
    uint8_t item[HALTER_ARCHIVE_ITEM_MAX];
    uint32_t item_len;
    uint32_t item_off;
} halter_archive_t;

/* Two passes over the source: section sizes/CRCs/manifest, then length and SHA-256. */
halter_status_t halter_archive_prepare(halter_archive_t *a, const halter_archive_source_t *src,
                                       const halter_archive_meta_t *meta);

/* Read archive bytes at offset (forward reads are sequential; backward reads restart). */
halter_status_t halter_archive_read(halter_archive_t *a, uint64_t offset, uint8_t *out, size_t len,
                                    size_t *got);

#endif /* HALTER_ARCHIVE_H */

/*
 * Storage engine (WBS 2.2): append-only NAND page writer, block allocator,
 * metadata checkpoint in internal flash, and recovery after reset.
 * Layout per docs/specs/HALTER_NAND_Layout_v0.6_draft.md.
 *
 * Block roles, in ascending order of good blocks (factory-bad skipped):
 *   first 4 good  -> event ring
 *   next 2 good   -> reserve (safe-stop only)
 *   all remaining -> ECG, used in ascending order, then the reserve
 *
 * Single writer: only the storage worker calls these functions.
 * V1: ECG blocks are never erased; ring blocks are erased only while not recording.
 */
#ifndef HALTER_STORAGE_H
#define HALTER_STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "halter/flash/nand_if.h"
#include "halter/flash/page.h"
#include "halter/storage/kv_if.h"

#ifndef HALTER_STORAGE_MAX_PAGE_SIZE
#define HALTER_STORAGE_MAX_PAGE_SIZE 4096u
#endif
#define HALTER_STORAGE_MAX_BLOCKS 8192u
#define HALTER_STORAGE_RING_BLOCKS 4u
#define HALTER_STORAGE_RESERVE_BLOCKS 2u
#define HALTER_STORAGE_CHECKPOINT_INTERVAL 8u /* ECG block closes between checkpoints */
#define HALTER_STORAGE_MAX_ATTEMPTS 3u        /* program attempts per page */
#define HALTER_STORAGE_BLOCK_FAIL_LIMIT 2u    /* failed pages before a block is retired */
#define HALTER_STORAGE_MAX_RUNTIME_BAD 127u
#define HALTER_STORAGE_APP_STATE_SIZE 16u     /* opaque lifecycle state kept in the checkpoint */
#define HALTER_STORAGE_LAYOUT_VERSION 1u

/* Internal-flash keys (NAND v0.6 section 6). */
#define HALTER_KV_KEY_FORMAT 0x0001u
#define HALTER_KV_KEY_CHECKPOINT 0x0002u
#define HALTER_KV_KEY_RUNTIME_BAD 0x0003u

#define HALTER_STORAGE_NO_BLOCK 0xFFFFu

typedef struct {
    uint32_t pages_scanned;
    uint32_t pages_valid;
    uint32_t pages_invalid;     /* torn, failed or corrupt: reported as gaps */
    uint32_t pages_duplicate;   /* identical retry copies, counted once */
    bool metadata_rebuilt;      /* format record or checkpoint was missing */
} halter_storage_recovery_t;

typedef struct {
    uint32_t pages_written;
    uint32_t pages_consumed;    /* programmed but not usable (failed/uncertain) */
    uint32_t ecc_corrected;
    uint32_t blocks_retired;    /* runtime bad */
    uint32_t checkpoints;
} halter_storage_stats_t;

typedef struct {
    halter_nand_t nand;
    halter_kv_t kv;
    uint32_t page_size;
    uint32_t pages_per_block;
    uint32_t block_count;

    uint8_t bad[HALTER_STORAGE_MAX_BLOCKS / 8u]; /* factory or runtime bad, bitmap */
    uint16_t runtime_bad[HALTER_STORAGE_MAX_RUNTIME_BAD];
    uint16_t runtime_bad_count;
    uint16_t ring[HALTER_STORAGE_RING_BLOCKS];
    uint16_t reserve[HALTER_STORAGE_RESERVE_BLOCKS];
    uint16_t first_ecg;

    /* Write cursors: next page to program is (block, index). */
    uint16_t ecg_block;
    uint32_t ecg_index;
    uint8_t ring_slot;
    uint32_t ring_index;
    uint8_t block_fails;
    uint8_t ring_block_fails;
    uint32_t ecg_closes_since_checkpoint;

    uint16_t page_sequence;     /* next value to write */
    uint32_t next_event_sequence;
    uint8_t app_state[HALTER_STORAGE_APP_STATE_SIZE];

    bool mounted;
    bool recording;
    bool ecg_full;
    bool fault;

    uint32_t last_page;         /* address of the last successfully written page */
    halter_storage_stats_t stats;

    uint8_t wbuf[HALTER_STORAGE_MAX_PAGE_SIZE];
    uint8_t rbuf[HALTER_STORAGE_MAX_PAGE_SIZE];
} halter_storage_t;

/* Bind devices. Fails if the geometry is invalid or larger than this build supports. */
halter_status_t halter_storage_init(halter_storage_t *st, halter_nand_t nand, halter_kv_t kv);

/*
 * Format an unformatted device: erase all good blocks, write layout, empty
 * runtime-bad list and checkpoint. Refused if a format record exists.
 */
halter_status_t halter_storage_format(halter_storage_t *st);

/*
 * Mount after reset: rebuild bad-block map, check layout, recover cursors by
 * scanning forward from the checkpoint. HALTER_ERR_ERASED: device unformatted.
 * HALTER_ERR_FORMAT: stored layout does not match this NAND (do not use).
 */
halter_status_t halter_storage_mount(halter_storage_t *st, halter_storage_recovery_t *report);

/*
 * Append one page. hdr->page_sequence (and first_event_sequence for EVENT
 * pages) are assigned here and written back to *hdr. ECG pages go to the ECG
 * region (into the reserve only if allow_reserve); EVENT pages to the ring.
 * HALTER_ERR_FULL: no capacity (caller safe-stops). HALTER_ERR_UNCERTAIN:
 * power lost mid-operation. Returns HALTER_OK only after read-back verification.
 */
halter_status_t halter_storage_write(halter_storage_t *st, halter_page_header_t *hdr,
                                     const uint8_t *samples, size_t samples_len,
                                     const halter_event_t *events, bool allow_reserve);

/* Recording flag gates erase: no erase of any block while recording. Writes a checkpoint. */
halter_status_t halter_storage_set_recording(halter_storage_t *st, bool recording);

/* Persist opaque lifecycle state with a checkpoint (on every state change). */
halter_status_t halter_storage_checkpoint(halter_storage_t *st,
                                          const uint8_t app_state[HALTER_STORAGE_APP_STATE_SIZE]);

/* Remaining ECG blocks after the cursor, excluding the reserve. */
uint32_t halter_storage_ecg_blocks_free(const halter_storage_t *st);

#endif /* HALTER_STORAGE_H */

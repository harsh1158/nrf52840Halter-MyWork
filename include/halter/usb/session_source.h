/*
 * Archive source backed by the storage engine's NAND: one session's ECG pages
 * (allocation order, first..last page of the session, invalid pages in that
 * range reported as gaps) and its event-ring events (physical order; each event
 * carries its sequence number). Read-only.
 */
#ifndef HALTER_SESSION_SOURCE_H
#define HALTER_SESSION_SOURCE_H

#include "halter/storage/storage.h"
#include "halter/usb/archive.h"

typedef struct {
    halter_storage_t *st;
    uint32_t session_id;
    uint32_t first_addr, last_addr; /* NAND page addresses; first > last if none */
    /* page iteration */
    uint32_t block, index;
    bool pages_done;
    /* event iteration */
    uint8_t ring_slot;
    uint32_t ring_page;
    uint8_t ev_index;
    halter_page_header_t ev_hdr;
    bool ev_page_loaded;
    uint8_t buf[4096];
    uint8_t ev_buf[4096];
} halter_session_source_t;

/* Scan for the session's page range. HALTER_ERR_ERASED if the session has no pages. */
halter_status_t halter_session_source_init(halter_session_source_t *s, halter_storage_t *st,
                                           uint32_t session_id, halter_archive_source_t *out);

/* As above, but with a known page range (from the session record): no full scan. */
halter_status_t halter_session_source_init_range(halter_session_source_t *s, halter_storage_t *st,
                                                 uint32_t session_id, uint32_t first_page,
                                                 uint32_t last_page, halter_archive_source_t *out);

#endif /* HALTER_SESSION_SOURCE_H */

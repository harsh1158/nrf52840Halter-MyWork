/*
 * NAND page record, layout v1 (docs/specs/HALTER_NAND_Layout_v0.6_draft.md section 4).
 * Page-size independent: P = page size from the NAND geometry.
 *
 *   0          header (32 bytes)
 *   32         sample frames, then 0xFF fill
 *   P-8 - 8*n  n events, ascending
 *   P-8        trailer: signature, page_sequence echo, CRC-32 over bytes 0..P-5
 *
 * NAND ECC status is checked by the driver layer before decode is called.
 */
#ifndef HALTER_PAGE_H
#define HALTER_PAGE_H

#include <stddef.h>
#include <stdint.h>

#include "halter/common/halter_status.h"
#include "halter/flash/nand_geometry.h"

#define HALTER_PAGE_HEADER_SIZE 32u
#define HALTER_PAGE_TRAILER_SIZE 8u
#define HALTER_PAGE_OVERHEAD (HALTER_PAGE_HEADER_SIZE + HALTER_PAGE_TRAILER_SIZE)

/* Layout positions for page size P (validate P with halter_page_size_valid). */
#define HALTER_PAGE_TRAILER_OFFSET(P) ((P) - HALTER_PAGE_TRAILER_SIZE)
#define HALTER_PAGE_CRC_OFFSET(P) ((P) - 4u)
#define HALTER_PAGE_BODY_SIZE(P) ((P) - HALTER_PAGE_OVERHEAD)

#define HALTER_PAGE_MAGIC 0x5048u     /* bytes 48 50, "HP" */
#define HALTER_PAGE_SIGNATURE 0x4348u /* bytes 48 43, "HC" */
#define HALTER_PAGE_VERSION 1u

#define HALTER_PAGE_TYPE_ECG 1u
#define HALTER_PAGE_TYPE_EVENT 2u

#define HALTER_LEAD_ONE 1u   /* 1 channel */
#define HALTER_LEAD_THREE 2u /* 3 channels */
#define HALTER_ENCODING_RAW24 1u

#define HALTER_PERCENT_UNKNOWN 255u
#define HALTER_STATUS_RESERVED_MASK 0x80u

#define HALTER_EVENT_SIZE 8u
#define HALTER_PAGE_MAX_EVENTS 255u /* event_count is u8; see halter_page_max_events() */
#define HALTER_EVENT_ACQUISITION_GAP 0x0204u

typedef struct {
    uint16_t code;
    uint16_t time_ref; /* ECG page: frame index; EVENT page: seconds after page epoch */
    uint32_t data;
} halter_event_t;

/* Decoded header. Fields not used by a page type must be zero. */
typedef struct {
    uint8_t page_type;
    uint8_t lead_mode; /* ECG only */
    uint8_t encoding;  /* ECG only */
    uint8_t status;
    uint8_t battery_percent;
    uint8_t flash_good_percent;
    uint16_t page_sequence;
    uint16_t sample_count; /* frames; ECG only */
    uint32_t session_id;
    uint32_t epoch_seconds;
    uint16_t epoch_ms;
    uint8_t event_count;
    int16_t accel_x; /* ECG only */
    int16_t accel_y;
    int16_t accel_z;
    uint16_t missed_count;         /* ECG only */
    uint32_t first_event_sequence; /* EVENT only */
} halter_page_header_t;

/* Channels per frame for a lead mode; 0 if invalid. */
unsigned halter_page_channels(uint8_t lead_mode);

/* Maximum events in a page with no samples: min(255, body / 8); 0 if size invalid. */
uint32_t halter_page_max_events(uint32_t page_size);

/* Maximum sample frames in a page of this size with no events; 0 if invalid. */
uint32_t halter_page_max_frames(uint32_t page_size, uint8_t lead_mode);

/*
 * Build a complete page of page_size bytes into `out`. `samples` holds
 * sample_count frames of RAW24 bytes (samples_len must equal
 * sample_count * channels * 3); `events` holds hdr->event_count entries.
 * Rejects anything decode would reject.
 */
halter_status_t halter_page_encode(const halter_page_header_t *hdr, const uint8_t *samples,
                                   size_t samples_len, const halter_event_t *events,
                                   uint8_t *out, uint32_t page_size);

/*
 * Validate and decode a page of page_size bytes. On HALTER_OK, *samples points
 * into `page`. Returns HALTER_ERR_ERASED for an all-0xFF page. Any other
 * non-OK result means the page is invalid and must not be used as data.
 */
halter_status_t halter_page_decode(const uint8_t *page, uint32_t page_size,
                                   halter_page_header_t *hdr, const uint8_t **samples,
                                   size_t *samples_len);

/* Read event i from a page that decoded OK with the same page_size. */
halter_status_t halter_page_get_event(const uint8_t *page, uint32_t page_size,
                                      const halter_page_header_t *hdr, unsigned index,
                                      halter_event_t *ev);

#endif /* HALTER_PAGE_H */

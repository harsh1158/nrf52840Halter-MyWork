/*
 * Acquisition pipeline (WBS 5.2 logic): ADS1293 samples -> NAND page records.
 *
 * - Missed samples (D-7): missed = hardware DRDY count - samples read. Each gap
 *   becomes an ACQUISITION_GAP event at the frame index after it; the page's
 *   missed_count is their sum. Samples are never invented.
 * - Codes above ADCMAX are not stored or clipped: counted as missed (so time stays
 *   exact) plus a SAMPLE_OUT_OF_RANGE event with the raw code.
 * - Page epoch = session start + (samples so far, including missed) x period (D-9).
 * - Staging (loss budget, NAND v0.6 s8): one completed page may wait for the
 *   storage writer; meanwhile at most cfg.staging_frames further frames are
 *   buffered (from the recording profile, halter/app/profile.h). One more returns
 *   HALTER_ERR_FULL: the caller must safe-stop.
 * - Page missed_count is u16: it saturates at 0xFFFF; the ACQUISITION_GAP events
 *   carry the exact counts.
 *
 * Single producer (the DRDY handler) and single consumer (the storage worker).
 * One lead (one channel) in V1.
 */
#ifndef HALTER_ACQUISITION_H
#define HALTER_ACQUISITION_H

#include <stdbool.h>
#include <stdint.h>

#include "halter/flash/page.h"

#ifndef HALTER_ACQ_MAX_PAGE_SIZE
#define HALTER_ACQ_MAX_PAGE_SIZE 4096u
#endif
#define HALTER_ACQ_STAGING_FRAMES 8u /* default profile: 30 ms stall budget at 266.67 SPS */
#define HALTER_ACQ_MAX_EVENTS 32u /* per page; keeps sample space predictable */
#define HALTER_EVENT_SAMPLE_OUT_OF_RANGE 0x0206u

typedef struct {
    uint32_t page_size;
    uint32_t session_id;
    uint32_t period_ns;      /* D-9: 3,750,000 */
    uint32_t adcmax;         /* ADS1293 full-scale code for the rate in use */
    uint32_t staging_frames; /* 1 .. frames per page - 1 (profile staging_frames) */
    uint64_t start_epoch_ms; /* wall time of sample 0 (0 if RTC invalid) */
} halter_acq_config_t;

/* Per-page status values captured when a page starts. */
typedef struct {
    uint8_t status;
    uint8_t battery_percent;
    uint8_t flash_good_percent;
    int16_t accel_x, accel_y, accel_z;
} halter_acq_status_t;

typedef struct {
    uint8_t samples[HALTER_ACQ_MAX_PAGE_SIZE];
    halter_event_t events[HALTER_ACQ_MAX_EVENTS];
    halter_page_header_t hdr;
    uint32_t frames;
} halter_acq_page_t;

typedef struct {
    halter_acq_config_t cfg;
    halter_acq_status_t status;
    uint32_t max_frames;     /* frames per page with no events */
    uint64_t position;       /* samples so far including missed */
    uint32_t reads;          /* samples read from the AFE */
    uint32_t last_drdy;      /* hardware DRDY count at the last read */
    bool started;
    halter_acq_page_t buf[2];
    uint8_t active;          /* buffer being filled */
    bool pending;            /* buf[!active] completed, waiting for storage */
    uint32_t total_missed;
    uint32_t total_out_of_range;
} halter_acq_t;

halter_status_t halter_acq_init(halter_acq_t *acq, const halter_acq_config_t *cfg);

/* Values for the next page header (from status, battery, storage, motion sensor). */
void halter_acq_set_status(halter_acq_t *acq, const halter_acq_status_t *status);

/*
 * One AFE sample: the code read and the hardware DRDY count at read time.
 * HALTER_ERR_FULL: staging limit reached (storage stalled), sample not accepted.
 */
halter_status_t halter_acq_on_sample(halter_acq_t *acq, uint32_t code, uint32_t drdy_count);

/* Attach an event (e.g. lead-off) at the current frame. */
halter_status_t halter_acq_add_event(halter_acq_t *acq, uint16_t code, uint32_t data);

/* Completed page waiting for storage, or NULL. Header fields are final except
 * page_sequence, which the storage engine assigns. */
halter_acq_page_t *halter_acq_pending_page(halter_acq_t *acq);

/* Storage has written (or durably handled) the pending page. */
void halter_acq_page_done(halter_acq_t *acq);

/* Stop: complete the partial page (if any frames) so it can be written. */
halter_status_t halter_acq_flush(halter_acq_t *acq);

#endif /* HALTER_ACQUISITION_H */

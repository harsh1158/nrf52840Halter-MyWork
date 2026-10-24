/*
 * Recording profile: every rate- and storage-dependent number derived from three
 * choices (lead mode, ADS1293 output rate, storage stall budget) and the NAND
 * geometry, so nothing downstream hardcodes them.
 *
 *   channels          = 1 (one lead) or 3 (three lead)
 *   frame_bytes       = 3 x channels                          (RAW24)
 *   period            = R1 R2 R3 / fS = rate_den / rate_num   (exact, integer us)
 *   data_rate         = frame_bytes x rate                    (bytes/s)
 *   frames_per_page   = floor((page_size - 40) / frame_bytes) (no events)
 *   page_duration     = frames_per_page x period
 *   staging_frames    = ceil(stall_us / period)               (frames buffered while
 *                       storage writes the previous page)
 *   power-cut loss    = frames_per_page + staging_frames      (worst unsaved data)
 *   capacity          = ecg_blocks x pages_per_block x page_duration (upper bound:
 *                       events and gaps use page space too)
 *
 * Missed samples: a storage stall longer than staging_frames x period would lose
 * ceil(stall / period) - staging_frames samples; V1 safe-stops instead of dropping
 * them (halter_profile_stall_missed). Missed samples from the AFE side (D-7) are
 * counted per page in missed_count (u16), up to HALTER_PROFILE_MAX_PAGE_MISSED.
 */
#ifndef HALTER_PROFILE_H
#define HALTER_PROFILE_H

#include <stdint.h>

#include "halter/afe/ads1293.h"
#include "halter/common/halter_status.h"

#define HALTER_PROFILE_MAX_PAGE_MISSED 0xFFFFu /* page missed_count is u16 */
#define HALTER_PROFILE_MAX_PERIOD_US 0xFFFFu   /* BLE capabilities and archive carry u16 us */

typedef struct {
    uint8_t lead_mode;           /* HALTER_LEAD_ONE or HALTER_LEAD_THREE */
    uint32_t rate_num, rate_den; /* output rate in Hz = num / den; must be exact on the ADS1293 */
    uint32_t page_size;
    uint32_t pages_per_block;
    uint32_t ecg_blocks;         /* good blocks available for ECG pages */
    uint32_t stall_us;           /* worst storage time per page (program, read-back, checkpoint) plus margin */
} halter_profile_in_t;

typedef struct {
    halter_profile_in_t in;
    halter_ads1293_rate_t afe;     /* R2, R3, period_ns, ADCMAX */
    uint32_t channels;
    uint32_t frame_bytes;
    uint32_t period_us;
    uint32_t data_rate_bps;        /* bytes per second, rounded up */
    uint32_t frames_per_page;
    uint32_t page_duration_ms;     /* rounded down */
    uint32_t staging_frames;
    uint32_t power_cut_loss_frames;
    uint32_t power_cut_loss_ms;    /* rounded up */
    uint32_t write_load_permille;  /* stall_us / page_duration, rounded up */
    uint64_t capacity_frames;
    uint32_t capacity_s;           /* rounded down */
} halter_profile_t;

/*
 * HALTER_ERR_UNSUPPORTED: rate not exact on the ADS1293, or period not a whole
 * number of microseconds (wire formats carry us). HALTER_ERR_ARG: invalid lead
 * mode or geometry, or a stall budget that needs a whole page of staging.
 */
halter_status_t halter_profile_compute(const halter_profile_in_t *in, halter_profile_t *out);

/* Samples a storage stall of stall_us would lose beyond staging (0 if it fits). */
uint32_t halter_profile_stall_missed(const halter_profile_t *p, uint32_t stall_us);

#endif /* HALTER_PROFILE_H */

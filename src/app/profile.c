#include "halter/app/profile.h"

#include <string.h>

#include "halter/flash/nand_geometry.h"
#include "halter/flash/page.h"

static uint64_t div_up(uint64_t a, uint64_t b)
{
    return (a + b - 1u) / b;
}

halter_status_t halter_profile_compute(const halter_profile_in_t *in, halter_profile_t *out)
{
    if (in == NULL || out == NULL || halter_page_channels(in->lead_mode) == 0u ||
        !halter_page_size_valid(in->page_size) || in->pages_per_block == 0u || in->stall_us == 0u) {
        return HALTER_ERR_ARG;
    }
    halter_profile_t p;
    memset(&p, 0, sizeof(p));
    p.in = *in;
    halter_status_t s = halter_ads1293_select_rate(in->rate_num, in->rate_den, &p.afe);
    if (s != HALTER_OK) {
        return s;
    }
    if ((p.afe.period_ns % 1000u) != 0u || p.afe.period_ns / 1000u > HALTER_PROFILE_MAX_PERIOD_US) {
        return HALTER_ERR_UNSUPPORTED;
    }
    p.channels = halter_page_channels(in->lead_mode);
    p.frame_bytes = 3u * p.channels;
    p.period_us = p.afe.period_ns / 1000u;
    p.data_rate_bps = (uint32_t)div_up((uint64_t)p.frame_bytes * in->rate_num, in->rate_den);
    p.frames_per_page = halter_page_max_frames(in->page_size, in->lead_mode);
    p.page_duration_ms = (uint32_t)(((uint64_t)p.frames_per_page * p.period_us) / 1000u);
    p.staging_frames = (uint32_t)div_up(in->stall_us, p.period_us);
    if (p.staging_frames >= p.frames_per_page) {
        return HALTER_ERR_ARG; /* storage could not keep up with acquisition */
    }
    p.power_cut_loss_frames = p.frames_per_page + p.staging_frames;
    p.power_cut_loss_ms = (uint32_t)div_up((uint64_t)p.power_cut_loss_frames * p.period_us, 1000u);
    p.write_load_permille =
        (uint32_t)div_up((uint64_t)in->stall_us * 1000u, (uint64_t)p.frames_per_page * p.period_us);
    p.capacity_frames = (uint64_t)in->ecg_blocks * in->pages_per_block * p.frames_per_page;
    p.capacity_s = (uint32_t)((p.capacity_frames * p.period_us) / 1000000u);
    *out = p;
    return HALTER_OK;
}

uint32_t halter_profile_stall_missed(const halter_profile_t *p, uint32_t stall_us)
{
    if (p == NULL || p->period_us == 0u) {
        return 0;
    }
    uint32_t frames = (uint32_t)div_up(stall_us, p->period_us);
    return frames > p->staging_frames ? frames - p->staging_frames : 0u;
}

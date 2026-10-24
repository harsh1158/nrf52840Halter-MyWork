#include "halter/acq/acquisition.h"

#include <string.h>

#include "halter/afe/ads1293.h"
#include "halter/util/raw24.h"

#define FRAME_BYTES 3u /* one lead, RAW24 */

static halter_acq_page_t *active(halter_acq_t *a)
{
    return &a->buf[a->active];
}

static uint32_t body(const halter_acq_t *a)
{
    return HALTER_PAGE_BODY_SIZE(a->cfg.page_size);
}

static bool fits(const halter_acq_t *a, uint32_t frames, uint32_t events)
{
    return events <= HALTER_ACQ_MAX_EVENTS && frames * FRAME_BYTES + events * HALTER_EVENT_SIZE <= body(a);
}

static void reset_page(halter_acq_page_t *p)
{
    memset(&p->hdr, 0, sizeof(p->hdr));
    p->frames = 0;
}

/* Page epoch from the sample position at which the page starts (D-9 timestamp rule). */
static void set_epoch(const halter_acq_t *a, halter_page_header_t *h, uint64_t pos)
{
    if (a->cfg.start_epoch_ms == 0u) {
        return; /* RTC invalid: epoch 0, status bit 4 clear */
    }
    uint64_t ms = a->cfg.start_epoch_ms + (pos * a->cfg.period_ns) / 1000000u;
    h->epoch_seconds = (uint32_t)(ms / 1000u);
    h->epoch_ms = (uint16_t)(ms % 1000u);
}

/* First content in an empty page: capture header values. */
static void open_page(halter_acq_t *a)
{
    halter_acq_page_t *p = active(a);
    if (p->frames != 0u || p->hdr.event_count != 0u) {
        return;
    }
    halter_page_header_t *h = &p->hdr;
    h->page_type = HALTER_PAGE_TYPE_ECG;
    h->lead_mode = HALTER_LEAD_ONE;
    h->encoding = HALTER_ENCODING_RAW24;
    h->status = a->status.status;
    h->battery_percent = a->status.battery_percent;
    h->flash_good_percent = a->status.flash_good_percent;
    h->session_id = a->cfg.session_id;
    h->accel_x = a->status.accel_x;
    h->accel_y = a->status.accel_y;
    h->accel_z = a->status.accel_z;
    set_epoch(a, h, a->position);
}

/* Complete the active page and make it pending. Events at the end (no frame after
 * them) move to the next page at index 0. */
static halter_status_t complete(halter_acq_t *a)
{
    halter_acq_page_t *p = active(a);
    if (p->frames == 0u) {
        return HALTER_OK;
    }
    if (a->pending) {
        return HALTER_ERR_FULL;
    }
    halter_event_t carry[HALTER_ACQ_MAX_EVENTS];
    uint8_t ncarry = 0, keep = 0;
    uint64_t missed = 0;
    for (uint8_t i = 0; i < p->hdr.event_count; i++) {
        if (p->events[i].time_ref >= p->frames) {
            carry[ncarry++] = p->events[i];
            continue;
        }
        if (p->events[i].code == HALTER_EVENT_ACQUISITION_GAP) {
            missed += p->events[i].data;
            if (p->events[i].time_ref == 0u) {
                p->hdr.status |= 0x40u; /* gap immediately before frame 0 */
            }
        }
        p->events[keep++] = p->events[i];
    }
    p->hdr.event_count = keep;
    p->hdr.sample_count = (uint16_t)p->frames;
    p->hdr.missed_count = missed > 0xFFFFu ? 0xFFFFu : (uint16_t)missed; /* events hold exact counts */
    a->pending = true;
    a->active ^= 1u;
    reset_page(active(a));
    if (ncarry > 0u) {
        open_page(a);
        for (uint8_t i = 0; i < ncarry; i++) {
            carry[i].time_ref = 0;
            active(a)->events[i] = carry[i];
        }
        active(a)->hdr.event_count = ncarry;
    }
    return HALTER_OK;
}

/* Make room for `events` more events and one more frame in the active page. */
static halter_status_t ensure_room(halter_acq_t *a, uint32_t events)
{
    halter_acq_page_t *p = active(a);
    if (fits(a, p->frames + 1u, p->hdr.event_count + events)) {
        return HALTER_OK;
    }
    halter_status_t s = complete(a);
    if (s != HALTER_OK) {
        return s;
    }
    p = active(a);
    return fits(a, p->frames + 1u, p->hdr.event_count + events) ? HALTER_OK : HALTER_ERR_LENGTH;
}

halter_status_t halter_acq_init(halter_acq_t *acq, const halter_acq_config_t *cfg)
{
    if (acq == NULL || cfg == NULL || !halter_page_size_valid(cfg->page_size) ||
        cfg->page_size > HALTER_ACQ_MAX_PAGE_SIZE || cfg->period_ns == 0u || cfg->adcmax == 0u || cfg->staging_frames == 0u ||
        cfg->staging_frames >= halter_page_max_frames(cfg->page_size, HALTER_LEAD_ONE)) {
        return HALTER_ERR_ARG;
    }
    memset(acq, 0, sizeof(*acq));
    acq->cfg = *cfg;
    acq->max_frames = halter_page_max_frames(cfg->page_size, HALTER_LEAD_ONE);
    acq->status.battery_percent = HALTER_PERCENT_UNKNOWN;
    acq->status.flash_good_percent = HALTER_PERCENT_UNKNOWN;
    return HALTER_OK;
}

void halter_acq_set_status(halter_acq_t *acq, const halter_acq_status_t *status)
{
    if (acq != NULL && status != NULL) {
        acq->status = *status;
    }
}

static halter_status_t add_event_at_frame(halter_acq_t *a, uint16_t code, uint32_t data)
{
    halter_acq_page_t *p = active(a);
    open_page(a);
    p->events[p->hdr.event_count].code = code;
    p->events[p->hdr.event_count].time_ref = (uint16_t)p->frames;
    p->events[p->hdr.event_count].data = data;
    p->hdr.event_count++;
    return HALTER_OK;
}

halter_status_t halter_acq_on_sample(halter_acq_t *acq, uint32_t code, uint32_t drdy_count)
{
    if (acq == NULL) {
        return HALTER_ERR_ARG;
    }
    /* Staging limit: a page is waiting for storage and staging_frames are already buffered. */
    if (acq->pending && active(acq)->frames >= acq->cfg.staging_frames) {
        return HALTER_ERR_FULL;
    }
    uint32_t missed = drdy_count - acq->last_drdy - 1u; /* wraps correctly */
    int32_t raw = 0;
    bool in_range = halter_ads1293_code_to_raw24(code, acq->cfg.adcmax, &raw) == HALTER_OK;
    uint32_t gap = missed + (in_range ? 0u : 1u);
    uint32_t need = (gap > 0u ? 1u : 0u) + (in_range ? 0u : 1u);

    halter_status_t s = ensure_room(acq, need);
    if (s != HALTER_OK) {
        return s;
    }
    if (acq->pending && active(acq)->frames >= acq->cfg.staging_frames) {
        return HALTER_ERR_FULL; /* completing made a page pending with frames staged */
    }
    if (!in_range) {
        (void)add_event_at_frame(acq, HALTER_EVENT_SAMPLE_OUT_OF_RANGE, code);
        acq->total_out_of_range++;
    }
    if (gap > 0u) {
        (void)add_event_at_frame(acq, HALTER_EVENT_ACQUISITION_GAP, gap);
        acq->total_missed += gap;
    }
    acq->last_drdy = drdy_count;
    acq->reads++;
    acq->position += gap;
    if (!in_range) {
        return HALTER_OK; /* nothing stored for this sample; the gap event accounts for it */
    }

    halter_acq_page_t *p = active(acq);
    open_page(acq);
    (void)halter_raw24_encode(raw, &p->samples[p->frames * FRAME_BYTES]);
    p->frames++;
    acq->position++;
    acq->started = true;

    if (!fits(acq, p->frames + 1u, p->hdr.event_count)) {
        /* Page full. If storage still holds the previous one, keep this as staged. */
        if (!acq->pending) {
            return complete(acq);
        }
    }
    return HALTER_OK;
}

halter_status_t halter_acq_add_event(halter_acq_t *acq, uint16_t code, uint32_t data)
{
    if (acq == NULL || code == 0u || code == HALTER_EVENT_ACQUISITION_GAP) {
        return HALTER_ERR_ARG; /* gaps come only from DRDY accounting */
    }
    halter_acq_page_t *p = active(acq);
    if (!fits(acq, p->frames + 1u, p->hdr.event_count + 1u)) {
        halter_status_t s = complete(acq);
        if (s != HALTER_OK) {
            return s;
        }
    }
    return add_event_at_frame(acq, code, data);
}

halter_acq_page_t *halter_acq_pending_page(halter_acq_t *acq)
{
    return (acq != NULL && acq->pending) ? &acq->buf[acq->active ^ 1u] : NULL;
}

void halter_acq_page_done(halter_acq_t *acq)
{
    if (acq == NULL || !acq->pending) {
        return;
    }
    acq->pending = false;
    reset_page(&acq->buf[acq->active ^ 1u]);
    /* A full active page that was waiting (staged) can complete now. */
    halter_acq_page_t *p = active(acq);
    if (p->frames > 0u && !fits(acq, p->frames + 1u, p->hdr.event_count)) {
        (void)complete(acq);
    }
}

halter_status_t halter_acq_flush(halter_acq_t *acq)
{
    if (acq == NULL) {
        return HALTER_ERR_ARG;
    }
    return complete(acq);
}

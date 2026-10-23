/*
 * Fuzz the NAND page decoder: any input must either decode to a page that
 * re-encodes to the same bytes, or be rejected. Never crash, never accept
 * data that does not round-trip.
 */
#include <stdlib.h>
#include <string.h>

#include "halter/flash/page.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static uint8_t page[4096];
    static uint8_t again[4096];
    static halter_event_t events[HALTER_PAGE_MAX_EVENTS];

    /* Inputs up to 2 KB are tested as 2 KB pages, larger as 4 KB pages.
     * Short inputs fill the page start; the rest stays erased (0xFF). */
    uint32_t ps = size <= 2048u ? 2048u : 4096u;
    memset(page, 0xFF, ps);
    memcpy(page, data, size < ps ? size : ps);

    halter_page_header_t h;
    const uint8_t *samples = NULL;
    size_t len = 0;
    if (halter_page_decode(page, ps, &h, &samples, &len) != HALTER_OK) {
        return 0;
    }
    for (unsigned i = 0; i < h.event_count; i++) {
        if (halter_page_get_event(page, ps, &h, i, &events[i]) != HALTER_OK) {
            abort();
        }
    }
    if (halter_page_encode(&h, samples, len, events, again, ps) != HALTER_OK ||
        memcmp(page, again, ps) != 0) {
        abort();
    }
    return 0;
}

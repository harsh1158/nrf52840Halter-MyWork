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
    static uint8_t page[HALTER_PAGE_SIZE];
    static uint8_t again[HALTER_PAGE_SIZE];
    static halter_event_t events[HALTER_PAGE_MAX_EVENTS];

    /* Short inputs fill the page start; the rest stays erased (0xFF). */
    memset(page, 0xFF, sizeof(page));
    memcpy(page, data, size < sizeof(page) ? size : sizeof(page));

    halter_page_header_t h;
    const uint8_t *samples = NULL;
    size_t len = 0;
    if (halter_page_decode(page, sizeof(page), &h, &samples, &len) != HALTER_OK) {
        return 0;
    }
    for (unsigned i = 0; i < h.event_count; i++) {
        if (halter_page_get_event(page, &h, i, &events[i]) != HALTER_OK) {
            abort();
        }
    }
    if (halter_page_encode(&h, samples, len, events, again, sizeof(again)) != HALTER_OK ||
        memcmp(page, again, sizeof(page)) != 0) {
        abort();
    }
    return 0;
}

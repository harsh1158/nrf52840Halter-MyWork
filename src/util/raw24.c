#include "halter/util/raw24.h"

#include <stddef.h>

halter_status_t halter_raw24_encode(int32_t value, uint8_t out[HALTER_RAW24_BYTES])
{
    if (out == NULL || value < HALTER_RAW24_MIN || value > HALTER_RAW24_MAX) {
        return HALTER_ERR_ARG;
    }
    uint32_t u = (uint32_t)value;
    out[0] = (uint8_t)u;
    out[1] = (uint8_t)(u >> 8);
    out[2] = (uint8_t)(u >> 16);
    return HALTER_OK;
}

int32_t halter_raw24_decode(const uint8_t in[HALTER_RAW24_BYTES])
{
    uint32_t u = (uint32_t)in[0] | ((uint32_t)in[1] << 8) | ((uint32_t)in[2] << 16);
    /* Sign-extend bit 23 without relying on implementation-defined shifts. */
    return (int32_t)(u ^ 0x800000u) - 0x800000;
}

/* RAW24: signed 24-bit two's complement samples, 3 bytes little-endian. */
#ifndef HALTER_RAW24_H
#define HALTER_RAW24_H

#include <stdint.h>

#include "halter/common/halter_status.h"

#define HALTER_RAW24_MIN (-8388608)
#define HALTER_RAW24_MAX 8388607
#define HALTER_RAW24_BYTES 3

/* Returns HALTER_ERR_ARG if value is outside [HALTER_RAW24_MIN, HALTER_RAW24_MAX]. */
halter_status_t halter_raw24_encode(int32_t value, uint8_t out[HALTER_RAW24_BYTES]);

/* Sign-extends to 32 bits. Every 3-byte pattern is a valid sample. */
int32_t halter_raw24_decode(const uint8_t in[HALTER_RAW24_BYTES]);

#endif /* HALTER_RAW24_H */

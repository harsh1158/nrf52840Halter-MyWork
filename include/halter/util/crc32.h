/*
 * CRC-32/IEEE (ISO-HDLC): reflected polynomial 0xEDB88320, init 0xFFFFFFFF,
 * final XOR 0xFFFFFFFF. Check value for "123456789" is 0xCBF43926.
 * Detects accidental corruption only; not authentication.
 */
#ifndef HALTER_CRC32_H
#define HALTER_CRC32_H

#include <stddef.h>
#include <stdint.h>

#define HALTER_CRC32_INIT 0xFFFFFFFFu

/* Incremental: crc = halter_crc32_update(HALTER_CRC32_INIT, ...); result = ~crc. */
uint32_t halter_crc32_update(uint32_t crc, const uint8_t *data, size_t len);

/* One-shot CRC of a buffer (data may be NULL only if len is 0). */
uint32_t halter_crc32(const uint8_t *data, size_t len);

#endif /* HALTER_CRC32_H */

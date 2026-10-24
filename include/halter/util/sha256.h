/*
 * SHA-256 (FIPS 180-4), used for USB export archive integrity (USB ICD s5).
 * Integrity digest only: not authentication or encryption.
 */
#ifndef HALTER_SHA256_H
#define HALTER_SHA256_H

#include <stddef.h>
#include <stdint.h>

#define HALTER_SHA256_SIZE 32u

typedef struct {
    uint32_t h[8];
    uint64_t length; /* bytes */
    uint8_t block[64];
    uint32_t used;
} halter_sha256_t;

void halter_sha256_init(halter_sha256_t *c);
void halter_sha256_update(halter_sha256_t *c, const uint8_t *data, size_t len);
void halter_sha256_final(halter_sha256_t *c, uint8_t out[HALTER_SHA256_SIZE]);

#endif /* HALTER_SHA256_H */

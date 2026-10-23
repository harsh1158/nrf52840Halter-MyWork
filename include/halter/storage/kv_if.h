/*
 * Small key-value store for metadata in MCU internal flash (NAND v0.6 section 6).
 * Implemented by Zephyr NVS/ZMS on target (WBS 3.x) and by kv_sim on host.
 *
 * Contract: a write is atomic. After a power cut the key holds either the
 * old or the new value, never a mix. A missing key reads as HALTER_ERR_ERASED.
 */
#ifndef HALTER_KV_IF_H
#define HALTER_KV_IF_H

#include <stddef.h>
#include <stdint.h>

#include "halter/common/halter_status.h"

#define HALTER_KV_MAX_VALUE 256u

typedef struct {
    halter_status_t (*read)(void *ctx, uint16_t key, uint8_t *buf, size_t cap, size_t *len);
    halter_status_t (*write)(void *ctx, uint16_t key, const uint8_t *data, size_t len);
} halter_kv_ops_t;

typedef struct {
    const halter_kv_ops_t *ops;
    void *ctx;
} halter_kv_t;

#endif /* HALTER_KV_IF_H */

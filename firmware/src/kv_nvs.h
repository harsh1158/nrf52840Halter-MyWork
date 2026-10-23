/* Internal-flash key-value store for HALTER metadata, on Zephyr NVS (storage_partition). */
#ifndef HALTER_KV_NVS_H
#define HALTER_KV_NVS_H

#include "halter/storage/kv_if.h"

/* Mount NVS on storage_partition and return the store. 0 on success. */
int halter_kv_nvs_init(halter_kv_t *kv);

/* Erase every record (bench reset only; destroys HALTER metadata). */
int halter_kv_nvs_clear(void);

#endif

/*
 * halter_kv_t on Zephyr NVS. NVS writes are atomic per record (CRC-protected
 * entries), matching the kv_if contract. NVS reclaims space by erasing a 4 KB
 * sector when one fills; that erase stalls the CPU (NAND v0.6 D-8), so the
 * storage engine keeps checkpoint writes rare. Enforcing "no GC while
 * recording" is lifecycle work (WBS 6.x).
 */
#include "kv_nvs.h"

#include <zephyr/drivers/flash.h>
#include <zephyr/fs/nvs.h>
#include <zephyr/storage/flash_map.h>

#define KV_PARTITION storage_partition

static struct nvs_fs g_fs;

static halter_status_t kv_read(void *ctx, uint16_t key, uint8_t *buf, size_t cap, size_t *len)
{
    (void)ctx;
    if (buf == NULL || len == NULL) {
        return HALTER_ERR_ARG;
    }
    ssize_t n = nvs_read(&g_fs, key, buf, cap);
    if (n == -ENOENT) {
        return HALTER_ERR_ERASED;
    }
    if (n < 0) {
        return HALTER_ERR_IO;
    }
    if ((size_t)n > cap) {
        return HALTER_ERR_LENGTH; /* stored value larger than buffer */
    }
    *len = (size_t)n;
    return HALTER_OK;
}

static halter_status_t kv_write(void *ctx, uint16_t key, const uint8_t *data, size_t len)
{
    (void)ctx;
    if (data == NULL || len > HALTER_KV_MAX_VALUE) {
        return HALTER_ERR_ARG;
    }
    ssize_t n = nvs_write(&g_fs, key, data, len);
    /* NVS returns 0 when the stored value is already identical. */
    return (n == (ssize_t)len || n == 0) ? HALTER_OK : HALTER_ERR_IO;
}

static const halter_kv_ops_t k_ops = {.read = kv_read, .write = kv_write};

int halter_kv_nvs_init(halter_kv_t *kv)
{
    const struct flash_area *fa;
    int rc = flash_area_open(FIXED_PARTITION_ID(KV_PARTITION), &fa);
    if (rc != 0) {
        return rc;
    }
    struct flash_pages_info info;
    rc = flash_get_page_info_by_offs(fa->fa_dev, fa->fa_off, &info);
    if (rc == 0) {
        g_fs.flash_device = fa->fa_dev;
        g_fs.offset = fa->fa_off;
        g_fs.sector_size = (uint16_t)info.size;
        g_fs.sector_count = (uint16_t)(fa->fa_size / info.size);
        rc = nvs_mount(&g_fs);
    }
    flash_area_close(fa);
    if (rc == 0) {
        kv->ops = &k_ops;
        kv->ctx = NULL;
    }
    return rc;
}

int halter_kv_nvs_clear(void)
{
    return nvs_clear(&g_fs);
}

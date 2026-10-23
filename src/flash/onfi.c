#include "halter/flash/onfi.h"

#include <string.h>

#include "halter/util/le.h"

uint16_t halter_onfi_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0x4F4Eu;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000u) ? (uint16_t)(((uint32_t)crc << 1) ^ 0x8005u) : (uint16_t)((uint32_t)crc << 1);
        }
    }
    return crc;
}

static void copy_ascii(char *dst, const uint8_t *src, size_t n)
{
    size_t end = n;
    while (end > 0u && (src[end - 1u] == ' ' || src[end - 1u] == 0u)) {
        end--;
    }
    for (size_t i = 0; i < end; i++) {
        dst[i] = (src[i] >= 0x20u && src[i] < 0x7Fu) ? (char)src[i] : '?';
    }
    dst[end] = '\0';
}

halter_status_t halter_onfi_parse(const uint8_t *data, size_t len, halter_onfi_info_t *info)
{
    if (data == NULL || info == NULL || len < HALTER_ONFI_COPY_SIZE) {
        return HALTER_ERR_ARG;
    }
    for (unsigned c = 0; c < HALTER_ONFI_COPIES; c++) {
        size_t off = (size_t)c * HALTER_ONFI_COPY_SIZE;
        if (off + HALTER_ONFI_COPY_SIZE > len) {
            break;
        }
        const uint8_t *p = data + off;
        if (memcmp(p, "ONFI", 4) != 0 || halter_onfi_crc16(p, 254) != halter_get_le16(p + 254)) {
            continue;
        }
        memset(info, 0, sizeof(*info));
        copy_ascii(info->manufacturer, p + 32, 12);
        copy_ascii(info->model, p + 44, 20);
        info->jedec_id = p[64];
        info->page_size = halter_get_le32(p + 80);
        info->spare_size = halter_get_le16(p + 84);
        info->pages_per_block = halter_get_le32(p + 92);
        info->blocks_per_lun = halter_get_le32(p + 96);
        info->luns = p[100];
        info->max_bad_blocks_per_lun = halter_get_le16(p + 103);
        info->programs_per_page = p[110];
        info->ecc_bits = p[112];
        info->t_prog_max_us = halter_get_le16(p + 133);
        info->t_bers_max_us = halter_get_le16(p + 135);
        info->t_r_max_us = halter_get_le16(p + 137);
        info->copy_used = c;
        return HALTER_OK;
    }
    return HALTER_ERR_CRC;
}

halter_status_t halter_onfi_geometry(const halter_onfi_info_t *info, halter_nand_geometry_t *g)
{
    if (info == NULL || g == NULL || info->luns != 1u ||
        info->max_bad_blocks_per_lun >= info->blocks_per_lun) {
        return HALTER_ERR_UNSUPPORTED;
    }
    g->page_size = info->page_size;
    g->spare_size = info->spare_size;
    g->pages_per_block = info->pages_per_block;
    g->block_count = info->blocks_per_lun;
    g->min_good_blocks = info->blocks_per_lun - info->max_bad_blocks_per_lun;
    return halter_nand_geometry_valid(g) ? HALTER_OK : HALTER_ERR_UNSUPPORTED;
}

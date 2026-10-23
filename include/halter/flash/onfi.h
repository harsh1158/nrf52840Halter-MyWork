/*
 * ONFI 1.0 parameter page (as used by the Alliance AS5F SPI NAND, datasheet
 * Rev 3.2 Table 11-3). The page holds 4 redundant 256-byte copies; each copy
 * ends with a CRC-16 (poly 0x8005, init 0x4F4E) over bytes 0..253.
 */
#ifndef HALTER_ONFI_H
#define HALTER_ONFI_H

#include <stddef.h>
#include <stdint.h>

#include "halter/common/halter_status.h"
#include "halter/flash/nand_geometry.h"

#define HALTER_ONFI_COPY_SIZE 256u
#define HALTER_ONFI_COPIES 4u

typedef struct {
    char manufacturer[13]; /* NUL-terminated, trailing spaces removed */
    char model[21];
    uint8_t jedec_id;
    uint32_t page_size;
    uint16_t spare_size;
    uint32_t pages_per_block;
    uint32_t blocks_per_lun;
    uint8_t luns;
    uint16_t max_bad_blocks_per_lun;
    uint8_t programs_per_page;
    uint8_t ecc_bits;
    uint16_t t_prog_max_us;
    uint16_t t_bers_max_us;
    uint16_t t_r_max_us;
    unsigned copy_used; /* which of the 4 copies passed CRC */
} halter_onfi_info_t;

uint16_t halter_onfi_crc16(const uint8_t *data, size_t len);

/*
 * Parse `len` bytes read from the parameter page (at least one 256-byte copy).
 * Uses the first copy with signature "ONFI" and a valid CRC.
 * HALTER_ERR_CRC if no copy is valid.
 */
halter_status_t halter_onfi_parse(const uint8_t *data, size_t len, halter_onfi_info_t *info);

/* Geometry described by the parameter page (min_good = blocks - max bad). */
halter_status_t halter_onfi_geometry(const halter_onfi_info_t *info, halter_nand_geometry_t *g);

#endif /* HALTER_ONFI_H */

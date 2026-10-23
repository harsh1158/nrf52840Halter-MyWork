/*
 * NAND device interface used by the storage layer. Implemented by the
 * physical SPI NAND driver (WBS 4.1) and by the host simulator (WBS 2.1).
 *
 * Rules every caller must follow (the simulator enforces them):
 * - program each page at most once between erases;
 * - program pages within a block in ascending order (skipping allowed);
 * - never program or erase a factory-bad block;
 * - after HALTER_ERR_UNCERTAIN, never assume the operation was cancelled:
 *   read the page back before deciding anything.
 */
#ifndef HALTER_NAND_IF_H
#define HALTER_NAND_IF_H

#include <stdbool.h>
#include <stdint.h>

#include "halter/common/halter_status.h"
#include "halter/flash/nand_geometry.h"

typedef enum {
    HALTER_NAND_ECC_OK = 0,
    HALTER_NAND_ECC_CORRECTED,    /* data valid; record telemetry */
    HALTER_NAND_ECC_UNCORRECTABLE /* data must not be used */
} halter_nand_ecc_t;

typedef struct {
    /* Read one main-area page (geometry page_size bytes) and its ECC result. */
    halter_status_t (*read_page)(void *ctx, uint32_t page, uint8_t *buf, halter_nand_ecc_t *ecc);
    /* Program one erased page. HALTER_ERR_IO: device reported program failure;
     * the page is consumed. HALTER_ERR_UNCERTAIN: outcome unknown (timeout). */
    halter_status_t (*program_page)(void *ctx, uint32_t page, const uint8_t *data);
    /* Erase one block. HALTER_ERR_IO: erase failure. HALTER_ERR_UNCERTAIN: outcome unknown. */
    halter_status_t (*erase_block)(void *ctx, uint32_t block);
    /* Factory bad-block marker as shipped. */
    halter_status_t (*is_factory_bad)(void *ctx, uint32_t block, bool *bad);
} halter_nand_ops_t;

typedef struct {
    const halter_nand_ops_t *ops;
    void *ctx;
    halter_nand_geometry_t geometry;
} halter_nand_t;

#endif /* HALTER_NAND_IF_H */

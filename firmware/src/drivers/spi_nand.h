/*
 * SPI NAND driver for Alliance AS5F38G04SND (single-bit SPI, internal ECC on).
 * Implements the HALTER NAND device interface (include/halter/flash/nand_if.h),
 * so the storage engine tested on the simulator runs unchanged on hardware.
 */
#ifndef HALTER_SPI_NAND_H
#define HALTER_SPI_NAND_H

#include <stdint.h>

#include "halter/flash/nand_if.h"

typedef struct {
    uint32_t read_max_us;    /* page read to cache incl. status polling */
    uint32_t program_max_us; /* program execute incl. status polling */
    uint32_t erase_max_us;
} halter_spi_nand_timing_t;

/*
 * Reset the device, check ID and ONFI geometry, and clear block lock so
 * program/erase are possible. Fails (no unlock) if the part is not the
 * expected one. On success *dev is ready for use.
 */
int halter_spi_nand_init(halter_nand_t *dev);

/* Restore block lock (A0 = power-on default). */
int halter_spi_nand_lock(void);

/* Worst-case busy times observed since init. */
halter_spi_nand_timing_t halter_spi_nand_timing(void);

#endif /* HALTER_SPI_NAND_H */

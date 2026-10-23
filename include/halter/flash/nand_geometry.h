/*
 * NAND geometry: everything above the driver uses this instead of fixed numbers.
 * The driver fills it from the identified part (WBS 4.1); a part whose ID is
 * not in the driver's verified table is not used.
 */
#ifndef HALTER_NAND_GEOMETRY_H
#define HALTER_NAND_GEOMETRY_H

#include <stdbool.h>
#include <stdint.h>

#define HALTER_NAND_PAGE_SIZE_MIN 2048u
#define HALTER_NAND_PAGE_SIZE_MAX 16384u

typedef struct {
    uint32_t page_size;       /* main area bytes, power of two */
    uint32_t spare_size;      /* not written by the application */
    uint32_t pages_per_block;
    uint32_t block_count;
    uint32_t min_good_blocks; /* datasheet guarantee */
} halter_nand_geometry_t;

/* Datasheet geometry of Alliance AS5F38G04SND-08LIN (Rev 3.2). Verify on hardware. */
#define HALTER_NAND_GEOMETRY_AS5F38G04SND                                   \
    {.page_size = 4096u, .spare_size = 256u, .pages_per_block = 64u,         \
     .block_count = 4096u, .min_good_blocks = 4016u}

/* Typical 1 Gbit 2 KB-page SPI NAND; used to test page-size independence. */
#define HALTER_NAND_GEOMETRY_TEST_2K                                         \
    {.page_size = 2048u, .spare_size = 64u, .pages_per_block = 64u,          \
     .block_count = 1024u, .min_good_blocks = 1004u}

/* True if the page size is supported by the page format. */
bool halter_page_size_valid(uint32_t page_size);

/* True if every field is in a supported range and consistent. */
bool halter_nand_geometry_valid(const halter_nand_geometry_t *g);

#endif /* HALTER_NAND_GEOMETRY_H */

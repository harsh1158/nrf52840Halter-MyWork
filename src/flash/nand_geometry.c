#include "halter/flash/nand_geometry.h"

#include <stddef.h>

static bool is_power_of_two(uint32_t v)
{
    return v != 0u && (v & (v - 1u)) == 0u;
}

bool halter_page_size_valid(uint32_t page_size)
{
    return is_power_of_two(page_size) && page_size >= HALTER_NAND_PAGE_SIZE_MIN &&
           page_size <= HALTER_NAND_PAGE_SIZE_MAX;
}

bool halter_nand_geometry_valid(const halter_nand_geometry_t *g)
{
    if (g == NULL || !halter_page_size_valid(g->page_size)) {
        return false;
    }
    /* Block numbers are stored as u16 in metadata; page addresses as u32. */
    return is_power_of_two(g->pages_per_block) && g->pages_per_block <= 1024u &&
           g->block_count >= 16u && g->block_count <= 65535u &&
           g->min_good_blocks > 0u && g->min_good_blocks <= g->block_count;
}

#include <stdio.h>
#include <string.h>

#include "test_harness.h"

#include "halter/flash/onfi.h"

static uint8_t g_page[1024];

static int load(void)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/onfi_as5f38g04snd.bin", HALTER_GOLDEN_DIR);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return 0;
    }
    size_t n = fread(g_page, 1, sizeof(g_page), f);
    fclose(f);
    return n == sizeof(g_page);
}

static void test_parse_datasheet_page(void)
{
    CHECK(load());
    halter_onfi_info_t info;
    CHECK_EQ(halter_onfi_parse(g_page, sizeof(g_page), &info), HALTER_OK);
    CHECK(strcmp(info.manufacturer, "ALLIANCE") == 0);
    CHECK(strcmp(info.model, "AS5F38G04SND-08LIN") == 0);
    CHECK_EQ(info.jedec_id, 0x52);
    CHECK_EQ(info.page_size, 4096);
    CHECK_EQ(info.spare_size, 256);
    CHECK_EQ(info.pages_per_block, 64);
    CHECK_EQ(info.blocks_per_lun, 4096);
    CHECK_EQ(info.max_bad_blocks_per_lun, 80);
    CHECK_EQ(info.programs_per_page, 1);
    CHECK_EQ(info.t_prog_max_us, 700);
    CHECK_EQ(info.t_bers_max_us, 3000);
    CHECK_EQ(info.t_r_max_us, 140);
    CHECK_EQ(info.copy_used, 0);
}

static void test_geometry_matches_datasheet_constant(void)
{
    CHECK(load());
    halter_onfi_info_t info;
    halter_nand_geometry_t g;
    const halter_nand_geometry_t want = HALTER_NAND_GEOMETRY_AS5F38G04SND;
    CHECK_EQ(halter_onfi_parse(g_page, sizeof(g_page), &info), HALTER_OK);
    CHECK_EQ(halter_onfi_geometry(&info, &g), HALTER_OK);
    CHECK(memcmp(&g, &want, sizeof(g)) == 0);
}

static void test_falls_back_to_redundant_copy(void)
{
    CHECK(load());
    g_page[50] ^= 0x01; /* corrupt copy 0 */
    halter_onfi_info_t info;
    CHECK_EQ(halter_onfi_parse(g_page, sizeof(g_page), &info), HALTER_OK);
    CHECK_EQ(info.copy_used, 1);
    g_page[256 + 3] = 'X'; /* bad signature in copy 1 */
    g_page[512 + 254] ^= 0xFF; /* bad CRC in copy 2 */
    CHECK_EQ(halter_onfi_parse(g_page, sizeof(g_page), &info), HALTER_OK);
    CHECK_EQ(info.copy_used, 3);
    g_page[768 + 100] ^= 0x02;
    CHECK_EQ(halter_onfi_parse(g_page, sizeof(g_page), &info), HALTER_ERR_CRC);
}

static void test_rejects_bad_input(void)
{
    halter_onfi_info_t info;
    uint8_t ff[256];
    memset(ff, 0xFF, sizeof(ff));
    CHECK_EQ(halter_onfi_parse(ff, sizeof(ff), &info), HALTER_ERR_CRC);
    CHECK_EQ(halter_onfi_parse(ff, 100, &info), HALTER_ERR_ARG);
    CHECK_EQ(halter_onfi_parse(NULL, 256, &info), HALTER_ERR_ARG);
    CHECK(load());
    CHECK_EQ(halter_onfi_parse(g_page, 256, &info), HALTER_OK); /* one copy is enough */
    info.luns = 2;
    halter_nand_geometry_t g;
    CHECK_EQ(halter_onfi_geometry(&info, &g), HALTER_ERR_UNSUPPORTED);
}

int main(void)
{
    RUN(test_parse_datasheet_page);
    RUN(test_geometry_matches_datasheet_constant);
    RUN(test_falls_back_to_redundant_copy);
    RUN(test_rejects_bad_input);
    return TEST_RESULT();
}

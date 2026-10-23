#include <string.h>

#include "test_harness.h"

#include "halter/flash/page.h"
#include "halter/sim/nand_sim.h"

/* Small geometries keep tests fast; both page sizes are covered. */
static halter_nand_geometry_t g_geo;
static halter_nand_sim_t *g_sim;
static halter_nand_t g_dev;
static uint8_t g_buf[HALTER_NAND_PAGE_SIZE_MAX];
static uint8_t g_pattern[HALTER_NAND_PAGE_SIZE_MAX];

static void setup(uint32_t seed)
{
    g_sim = halter_nand_sim_create(&g_geo, seed);
    CHECK(g_sim != NULL);
    g_dev = halter_nand_sim_device(g_sim);
    for (uint32_t i = 0; i < g_geo.page_size; i++) {
        g_pattern[i] = (uint8_t)(i * 7u + 3u);
    }
}

static void teardown(void)
{
    halter_nand_sim_destroy(g_sim);
    g_sim = NULL;
}

static halter_status_t rd(uint32_t page, halter_nand_ecc_t *ecc)
{
    return g_dev.ops->read_page(g_dev.ctx, page, g_buf, ecc);
}

static halter_status_t pg(uint32_t page)
{
    return g_dev.ops->program_page(g_dev.ctx, page, g_pattern);
}

static halter_status_t er(uint32_t block)
{
    return g_dev.ops->erase_block(g_dev.ctx, block);
}

static int buf_all_ff(void)
{
    for (uint32_t i = 0; i < g_geo.page_size; i++) {
        if (g_buf[i] != 0xFFu) {
            return 0;
        }
    }
    return 1;
}

static uint64_t violations(void)
{
    return halter_nand_sim_stats(g_sim).violations;
}

static void test_fresh_device_is_erased(void)
{
    setup(1);
    halter_nand_ecc_t ecc = HALTER_NAND_ECC_UNCORRECTABLE;
    CHECK_EQ(rd(0, &ecc), HALTER_OK);
    CHECK(buf_all_ff());
    CHECK_EQ(ecc, HALTER_NAND_ECC_OK);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 0), HALTER_SIM_PAGE_ERASED);
    teardown();
}

static void test_program_read_back(void)
{
    setup(1);
    halter_nand_ecc_t ecc;
    CHECK_EQ(pg(5), HALTER_OK);
    CHECK_EQ(rd(5, &ecc), HALTER_OK);
    CHECK(memcmp(g_buf, g_pattern, g_geo.page_size) == 0);
    CHECK_EQ(ecc, HALTER_NAND_ECC_OK);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 5), HALTER_SIM_PAGE_PROGRAMMED);
    CHECK_EQ(violations(), 0);
    teardown();
}

static void test_second_program_is_violation(void)
{
    setup(1);
    halter_nand_ecc_t ecc;
    CHECK_EQ(pg(5), HALTER_OK);
    g_pattern[0] ^= 0xFF;
    CHECK_EQ(pg(5), HALTER_ERR_STATE);
    CHECK_EQ(violations(), 1);
    g_pattern[0] ^= 0xFF;
    CHECK_EQ(rd(5, &ecc), HALTER_OK);
    CHECK(memcmp(g_buf, g_pattern, g_geo.page_size) == 0); /* unchanged */
    teardown();
}

static void test_out_of_order_program_is_violation(void)
{
    setup(1);
    CHECK_EQ(pg(5), HALTER_OK);
    CHECK_EQ(pg(4), HALTER_ERR_STATE); /* backwards within block */
    CHECK_EQ(violations(), 1);
    CHECK_EQ(pg(7), HALTER_OK);        /* skipping forward is allowed */
    CHECK_EQ(pg(g_geo.pages_per_block), HALTER_OK); /* other block independent */
    CHECK_EQ(er(0), HALTER_OK);
    CHECK_EQ(pg(0), HALTER_OK);        /* erase resets the order */
    CHECK_EQ(violations(), 1);
    teardown();
}

static void test_erase_restores_block(void)
{
    setup(1);
    halter_nand_ecc_t ecc;
    uint32_t ppb = g_geo.pages_per_block;
    CHECK_EQ(pg(ppb + 0), HALTER_OK);
    CHECK_EQ(pg(ppb + ppb - 1u), HALTER_OK);
    CHECK_EQ(pg(0), HALTER_OK); /* other block untouched by erase */
    CHECK_EQ(er(1), HALTER_OK);
    CHECK_EQ(halter_nand_sim_erase_count(g_sim, 1), 1);
    CHECK_EQ(rd(ppb, &ecc), HALTER_OK);
    CHECK(buf_all_ff());
    CHECK_EQ(halter_nand_sim_page_state(g_sim, ppb + ppb - 1u), HALTER_SIM_PAGE_ERASED);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 0), HALTER_SIM_PAGE_PROGRAMMED);
    CHECK_EQ(pg(ppb), HALTER_OK); /* programmable again after erase */
    CHECK_EQ(violations(), 0);
    teardown();
}

static void test_factory_bad_block(void)
{
    setup(1);
    halter_nand_ecc_t ecc;
    bool bad = false;
    halter_nand_sim_mark_factory_bad(g_sim, 2);
    CHECK_EQ(g_dev.ops->is_factory_bad(g_dev.ctx, 2, &bad), HALTER_OK);
    CHECK(bad);
    CHECK_EQ(g_dev.ops->is_factory_bad(g_dev.ctx, 3, &bad), HALTER_OK);
    CHECK(!bad);
    CHECK_EQ(pg(2u * g_geo.pages_per_block), HALTER_ERR_STATE);
    CHECK_EQ(er(2), HALTER_ERR_STATE);
    CHECK_EQ(violations(), 2);
    CHECK_EQ(rd(2u * g_geo.pages_per_block, &ecc), HALTER_OK); /* marker read is allowed */
    teardown();
}

static void test_program_failure_consumes_page(void)
{
    setup(7);
    halter_nand_ecc_t ecc;
    halter_nand_sim_fail_program(g_sim, 3);
    CHECK_EQ(pg(3), HALTER_ERR_IO);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 3), HALTER_SIM_PAGE_TORN);
    CHECK_EQ(rd(3, &ecc), HALTER_OK);
    CHECK_EQ(ecc, HALTER_NAND_ECC_UNCORRECTABLE);
    CHECK_EQ(pg(3), HALTER_ERR_STATE); /* never reprogram a consumed page */
    CHECK_EQ(violations(), 1);
    CHECK_EQ(pg(4), HALTER_OK); /* one-shot */
    CHECK_EQ(er(0), HALTER_OK);
    CHECK_EQ(pg(3), HALTER_OK);
    teardown();
}

static void test_erase_failure(void)
{
    setup(7);
    CHECK_EQ(pg(0), HALTER_OK);
    halter_nand_sim_fail_erase(g_sim, 0);
    CHECK_EQ(er(0), HALTER_ERR_IO);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 0), HALTER_SIM_PAGE_TORN);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 1), HALTER_SIM_PAGE_ERASED);
    CHECK_EQ(er(0), HALTER_OK);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 0), HALTER_SIM_PAGE_ERASED);
    teardown();
}

static void test_ecc_outcomes(void)
{
    setup(1);
    halter_nand_ecc_t ecc;
    CHECK_EQ(pg(1), HALTER_OK);
    CHECK_EQ(pg(2), HALTER_OK);
    halter_nand_sim_set_read_ecc(g_sim, 1, HALTER_NAND_ECC_CORRECTED);
    halter_nand_sim_set_read_ecc(g_sim, 2, HALTER_NAND_ECC_UNCORRECTABLE);
    CHECK_EQ(rd(1, &ecc), HALTER_OK);
    CHECK_EQ(ecc, HALTER_NAND_ECC_CORRECTED);
    CHECK(memcmp(g_buf, g_pattern, g_geo.page_size) == 0);
    CHECK_EQ(rd(2, &ecc), HALTER_OK);
    CHECK_EQ(ecc, HALTER_NAND_ECC_UNCORRECTABLE);
    CHECK(memcmp(g_buf, g_pattern, g_geo.page_size) != 0);
    CHECK_EQ(er(0), HALTER_OK); /* erase clears injected ECC state */
    CHECK_EQ(rd(1, &ecc), HALTER_OK);
    CHECK_EQ(ecc, HALTER_NAND_ECC_OK);
    teardown();
}

static void test_timeout_outcomes(void)
{
    setup(3);
    halter_nand_ecc_t ecc;
    halter_nand_sim_timeout_next(g_sim, HALTER_SIM_TIMEOUT_COMPLETED);
    CHECK_EQ(pg(1), HALTER_ERR_UNCERTAIN);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 1), HALTER_SIM_PAGE_PROGRAMMED);
    CHECK_EQ(rd(1, &ecc), HALTER_OK);
    CHECK(memcmp(g_buf, g_pattern, g_geo.page_size) == 0);
    /* Assuming the timed-out program was cancelled and retrying is a violation. */
    CHECK_EQ(pg(1), HALTER_ERR_STATE);
    CHECK_EQ(violations(), 1);

    halter_nand_sim_timeout_next(g_sim, HALTER_SIM_TIMEOUT_NOT_STARTED);
    CHECK_EQ(pg(2), HALTER_ERR_UNCERTAIN);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 2), HALTER_SIM_PAGE_ERASED);

    halter_nand_sim_timeout_next(g_sim, HALTER_SIM_TIMEOUT_TORN);
    CHECK_EQ(pg(3), HALTER_ERR_UNCERTAIN);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 3), HALTER_SIM_PAGE_TORN);

    halter_nand_sim_timeout_next(g_sim, HALTER_SIM_TIMEOUT_NOT_STARTED);
    CHECK_EQ(er(0), HALTER_ERR_UNCERTAIN);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 1), HALTER_SIM_PAGE_PROGRAMMED);
    teardown();
}

static void test_power_cut_during_program(void)
{
    setup(11);
    halter_nand_ecc_t ecc;
    halter_nand_sim_power_cut_after(g_sim, 2);
    CHECK_EQ(pg(0), HALTER_OK);
    CHECK_EQ(pg(1), HALTER_OK);
    CHECK_EQ(pg(2), HALTER_ERR_UNCERTAIN);
    CHECK_EQ(rd(0, &ecc), HALTER_ERR_STATE); /* device off */
    CHECK_EQ(pg(3), HALTER_ERR_STATE);
    halter_nand_sim_power_on(g_sim);
    CHECK_EQ(rd(0, &ecc), HALTER_OK);
    CHECK(memcmp(g_buf, g_pattern, g_geo.page_size) == 0);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 2), HALTER_SIM_PAGE_TORN);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 3), HALTER_SIM_PAGE_ERASED);
    CHECK_EQ(pg(3), HALTER_OK);
    CHECK_EQ(violations(), 0);
    teardown();
}

static void test_power_cut_during_erase(void)
{
    setup(11);
    CHECK_EQ(pg(0), HALTER_OK);
    CHECK_EQ(pg(1), HALTER_OK);
    halter_nand_sim_power_cut_after(g_sim, 0);
    CHECK_EQ(er(0), HALTER_ERR_UNCERTAIN);
    halter_nand_sim_power_on(g_sim);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 0), HALTER_SIM_PAGE_TORN);
    CHECK_EQ(halter_nand_sim_page_state(g_sim, 2), HALTER_SIM_PAGE_ERASED);
    CHECK_EQ(er(0), HALTER_OK); /* recovery re-erases */
    CHECK_EQ(halter_nand_sim_erase_count(g_sim, 0), 2);
    teardown();
}

static void test_torn_page_never_decodes_valid(void)
{
    /* A valid HALTER page torn at a random point must never be accepted. */
    halter_page_header_t h;
    memset(&h, 0, sizeof(h));
    h.page_type = HALTER_PAGE_TYPE_ECG;
    h.lead_mode = HALTER_LEAD_ONE;
    h.encoding = HALTER_ENCODING_RAW24;
    h.battery_percent = 50;
    h.flash_good_percent = 50;
    h.sample_count = (uint16_t)halter_page_max_frames(g_geo.page_size, HALTER_LEAD_ONE);
    static uint8_t samples[HALTER_NAND_PAGE_SIZE_MAX];
    for (size_t i = 0; i < sizeof(samples); i++) {
        samples[i] = (uint8_t)(i * 13u);
    }
    size_t samples_len = (size_t)h.sample_count * 3u;

    for (uint32_t seed = 1; seed <= 200; seed++) {
        setup(seed);
        CHECK_EQ(halter_page_encode(&h, samples, samples_len, NULL, g_pattern, g_geo.page_size),
                 HALTER_OK);
        halter_nand_sim_power_cut_after(g_sim, 0);
        CHECK_EQ(pg(0), HALTER_ERR_UNCERTAIN);
        halter_nand_sim_power_on(g_sim);
        halter_nand_ecc_t ecc;
        CHECK_EQ(rd(0, &ecc), HALTER_OK);
        halter_page_header_t d;
        const uint8_t *s = NULL;
        size_t len = 0;
        CHECK(halter_page_decode(g_buf, g_geo.page_size, &d, &s, &len) != HALTER_OK);
        CHECK_EQ(ecc, HALTER_NAND_ECC_UNCORRECTABLE);
        teardown();
    }

    /* Untorn program of the same page decodes. */
    setup(1);
    CHECK_EQ(halter_page_encode(&h, samples, samples_len, NULL, g_pattern, g_geo.page_size),
             HALTER_OK);
    CHECK_EQ(pg(0), HALTER_OK);
    halter_nand_ecc_t ecc;
    CHECK_EQ(rd(0, &ecc), HALTER_OK);
    halter_page_header_t d;
    const uint8_t *s = NULL;
    size_t len = 0;
    CHECK_EQ(halter_page_decode(g_buf, g_geo.page_size, &d, &s, &len), HALTER_OK);
    teardown();
}

static void test_deterministic_per_seed(void)
{
    static uint8_t first[HALTER_NAND_PAGE_SIZE_MAX];
    halter_nand_ecc_t ecc;
    for (int run = 0; run < 2; run++) {
        setup(42);
        halter_nand_sim_fail_program(g_sim, 0);
        CHECK_EQ(pg(0), HALTER_ERR_IO);
        CHECK_EQ(rd(0, &ecc), HALTER_OK);
        if (run == 0) {
            memcpy(first, g_buf, g_geo.page_size);
        } else {
            CHECK(memcmp(first, g_buf, g_geo.page_size) == 0);
        }
        teardown();
    }
}

static void test_timing_model(void)
{
    setup(1);
    uint64_t xfer = (uint64_t)g_geo.page_size * 8u * 1000000u / 8000000u; /* 8 MHz */
    halter_nand_ecc_t ecc;
    CHECK_EQ(pg(0), HALTER_OK);
    CHECK_EQ(halter_nand_sim_stats(g_sim).elapsed_us, xfer + 700u);
    CHECK_EQ(rd(0, &ecc), HALTER_OK);
    CHECK_EQ(halter_nand_sim_stats(g_sim).elapsed_us, 2u * xfer + 700u + 140u);
    CHECK_EQ(er(0), HALTER_OK);
    CHECK_EQ(halter_nand_sim_stats(g_sim).elapsed_us, 2u * xfer + 700u + 140u + 3000u);
    halter_sim_stats_t st = halter_nand_sim_stats(g_sim);
    CHECK(st.reads == 1 && st.programs == 1 && st.erases == 1);
    teardown();
}

static void test_bounds_and_create(void)
{
    setup(1);
    halter_nand_ecc_t ecc;
    uint32_t pages = g_geo.block_count * g_geo.pages_per_block;
    CHECK_EQ(rd(pages, &ecc), HALTER_ERR_ARG);
    CHECK_EQ(pg(pages), HALTER_ERR_ARG);
    CHECK_EQ(er(g_geo.block_count), HALTER_ERR_ARG);
    CHECK_EQ(g_dev.ops->read_page(g_dev.ctx, 0, NULL, &ecc), HALTER_ERR_ARG);
    CHECK_EQ(g_dev.geometry.page_size, g_geo.page_size);
    teardown();

    halter_nand_geometry_t bad = g_geo;
    bad.page_size = 1000;
    CHECK(halter_nand_sim_create(&bad, 1) == NULL);
    CHECK(halter_nand_sim_create(NULL, 1) == NULL);
}

static void test_full_size_fitted_part(void)
{
    /* Full 8 Gbit geometry: storage is allocated only for programmed pages. */
    const halter_nand_geometry_t as5f = HALTER_NAND_GEOMETRY_AS5F38G04SND;
    halter_nand_sim_t *s = halter_nand_sim_create(&as5f, 1);
    CHECK(s != NULL);
    halter_nand_t d = halter_nand_sim_device(s);
    static uint8_t data[4096];
    memset(data, 0xA5, sizeof(data));
    uint32_t last = as5f.block_count * as5f.pages_per_block - 1u;
    CHECK_EQ(d.ops->program_page(d.ctx, last, data), HALTER_OK);
    static uint8_t back[4096];
    halter_nand_ecc_t ecc;
    CHECK_EQ(d.ops->read_page(d.ctx, last, back, &ecc), HALTER_OK);
    CHECK(memcmp(back, data, sizeof(data)) == 0);
    CHECK_EQ(d.ops->erase_block(d.ctx, as5f.block_count - 1u), HALTER_OK);
    halter_nand_sim_destroy(s);
}

int main(void)
{
    static const halter_nand_geometry_t geos[] = {
        {.page_size = 4096u, .spare_size = 256u, .pages_per_block = 64u, .block_count = 32u,
         .min_good_blocks = 30u},
        {.page_size = 2048u, .spare_size = 64u, .pages_per_block = 64u, .block_count = 32u,
         .min_good_blocks = 30u},
    };
    for (size_t i = 0; i < sizeof(geos) / sizeof(geos[0]); i++) {
        g_geo = geos[i];
        printf("--- page size %u ---\n", (unsigned)g_geo.page_size);
        RUN(test_fresh_device_is_erased);
        RUN(test_program_read_back);
        RUN(test_second_program_is_violation);
        RUN(test_out_of_order_program_is_violation);
        RUN(test_erase_restores_block);
        RUN(test_factory_bad_block);
        RUN(test_program_failure_consumes_page);
        RUN(test_erase_failure);
        RUN(test_ecc_outcomes);
        RUN(test_timeout_outcomes);
        RUN(test_power_cut_during_program);
        RUN(test_power_cut_during_erase);
        RUN(test_torn_page_never_decodes_valid);
        RUN(test_deterministic_per_seed);
        RUN(test_timing_model);
        RUN(test_bounds_and_create);
    }
    RUN(test_full_size_fitted_part);
    return TEST_RESULT();
}

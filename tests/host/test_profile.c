/* Recording profile equations (lead mode, rate, storage -> derived numbers).
 * Expected values are worked by hand from the equations in profile.h. */
#include "test_harness.h"

#include "halter/acq/acquisition.h"
#include "halter/app/profile.h"
#include "halter/flash/page.h"

/* AS5F38G04SND-08LIN after format: 4096 - 10 factory bad - 4 ring - 2 reserve. */
static halter_profile_in_t base(uint8_t lead, uint32_t num, uint32_t den)
{
    halter_profile_in_t in = {.lead_mode = lead, .rate_num = num, .rate_den = den,
                              .page_size = 4096, .pages_per_block = 64, .ecg_blocks = 4080,
                              .stall_us = 30000};
    return in;
}

static void test_one_lead_default(void)
{
    halter_profile_in_t in = base(HALTER_LEAD_ONE, 800, 3);
    halter_profile_t p;
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_OK);
    CHECK_EQ(p.afe.r2, 6);
    CHECK_EQ(p.afe.r3, 16);
    CHECK_EQ(p.afe.adcmax, 0xF30000u);
    CHECK_EQ(p.channels, 1);
    CHECK_EQ(p.frame_bytes, 3);
    CHECK_EQ(p.period_us, 3750);
    CHECK_EQ(p.data_rate_bps, 800);
    CHECK_EQ(p.frames_per_page, 1352);          /* (4096 - 40) / 3 */
    CHECK_EQ(p.page_duration_ms, 5070);         /* 1352 x 3.75 ms */
    CHECK_EQ(p.staging_frames, 8);              /* 30 ms / 3.75 ms */
    CHECK_EQ(p.staging_frames, HALTER_ACQ_STAGING_FRAMES); /* acquisition default matches */
    CHECK_EQ(p.power_cut_loss_frames, 1360);
    CHECK_EQ(p.power_cut_loss_ms, 5100);
    CHECK_EQ(p.write_load_permille, 6);         /* 30 / 5070, rounded up */
    CHECK_EQ(p.capacity_frames, 353034240ull);  /* 4080 x 64 x 1352 */
    CHECK_EQ(p.capacity_s, 1323878);            /* about 15.3 days */
}

static void test_three_lead(void)
{
    halter_profile_in_t in = base(HALTER_LEAD_THREE, 800, 3);
    halter_profile_t p;
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_OK);
    CHECK_EQ(p.channels, 3);
    CHECK_EQ(p.frame_bytes, 9);
    CHECK_EQ(p.data_rate_bps, 2400);
    CHECK_EQ(p.frames_per_page, 450);
    CHECK_EQ(p.page_duration_ms, 1687);         /* 1687.5 */
    CHECK_EQ(p.power_cut_loss_frames, 458);
    CHECK_EQ(p.power_cut_loss_ms, 1718);        /* 1717.5 rounded up */
    CHECK_EQ(p.write_load_permille, 18);
    CHECK_EQ(p.capacity_frames, 117504000ull);
    CHECK_EQ(p.capacity_s, 440640);             /* 5.1 days */
}

static void test_other_rates(void)
{
    halter_profile_t p;
    halter_profile_in_t in = base(HALTER_LEAD_ONE, 400, 1);
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_OK);
    CHECK_EQ(p.period_us, 2500);
    CHECK_EQ(p.afe.adcmax, 0x800000u);
    CHECK_EQ(p.data_rate_bps, 1200);
    CHECK_EQ(p.staging_frames, 12);
    CHECK_EQ(p.capacity_s, 882585);             /* 353,034,240 x 2.5 ms */

    in = base(HALTER_LEAD_ONE, 1600, 1);
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_OK);
    CHECK_EQ(p.period_us, 625);
    CHECK_EQ(p.staging_frames, 48);

    in = base(HALTER_LEAD_ONE, 250, 1);         /* not exact on the ADS1293 */
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_ERR_UNSUPPORTED);
    in = base(HALTER_LEAD_ONE, 1280, 1);        /* exact, but 781.25 us period */
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_ERR_UNSUPPORTED);
}

static void test_page_size_and_limits(void)
{
    halter_profile_t p;
    halter_profile_in_t in = base(HALTER_LEAD_ONE, 800, 3);
    in.page_size = 2048;
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_OK);
    CHECK_EQ(p.frames_per_page, 669);           /* (2048 - 40) / 3 */

    in = base(HALTER_LEAD_ONE, 800, 3);
    in.stall_us = 1351u * 3750u;                /* staging one frame short of a page */
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_OK);
    in.stall_us = 1352u * 3750u;                /* would need a whole page */
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_ERR_ARG);

    in = base(0, 800, 3);
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_ERR_ARG);
    in = base(3, 800, 3);
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_ERR_ARG);
    in = base(HALTER_LEAD_ONE, 800, 3);
    in.page_size = 3000;
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_ERR_ARG);
    in = base(HALTER_LEAD_ONE, 800, 3);
    in.stall_us = 0;
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_ERR_ARG);
    CHECK_EQ(halter_profile_compute(NULL, &p), HALTER_ERR_ARG);
}

static void test_stall_missed(void)
{
    halter_profile_in_t in = base(HALTER_LEAD_ONE, 800, 3);
    halter_profile_t p;
    CHECK_EQ(halter_profile_compute(&in, &p), HALTER_OK);
    CHECK_EQ(halter_profile_stall_missed(&p, 0), 0);
    CHECK_EQ(halter_profile_stall_missed(&p, 30000), 0);   /* exactly the budget */
    CHECK_EQ(halter_profile_stall_missed(&p, 30001), 1);   /* 9 periods - 8 staged */
    CHECK_EQ(halter_profile_stall_missed(&p, 100000), 19); /* 27 - 8 */
    CHECK_EQ(halter_profile_stall_missed(NULL, 100000), 0);
}

int main(void)
{
    RUN(test_one_lead_default);
    RUN(test_three_lead);
    RUN(test_other_rates);
    RUN(test_page_size_and_limits);
    RUN(test_stall_missed);
    return TEST_RESULT();
}

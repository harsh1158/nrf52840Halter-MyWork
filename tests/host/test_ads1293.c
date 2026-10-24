/* WBS 5.1 (host): ADS1293 driver logic against the register-level simulator. */
#include <string.h>

#include "test_harness.h"

#include "halter/afe/ads1293.h"
#include "halter/sim/ads1293_sim.h"

static halter_ads1293_sim_t *g_sim;
static halter_afe_bus_t g_bus;

static void setup(void)
{
    g_sim = halter_ads1293_sim_create();
    g_bus = halter_ads1293_sim_bus(g_sim);
}

static void teardown(void)
{
    halter_ads1293_sim_destroy(g_sim);
}

static void start_default(void)
{
    halter_ads1293_config_t cfg;
    CHECK_EQ(halter_ads1293_default_config(&cfg), HALTER_OK);
    CHECK_EQ(halter_ads1293_configure_and_start(&g_bus, &cfg), HALTER_OK);
}

static void test_rate_selection(void)
{
    halter_ads1293_rate_t r;
    /* D-9: 266.67 SPS = 800/3 Hz -> R2 6, R3 16, period exactly 3.75 ms, ADCMAX 0xF30000. */
    CHECK_EQ(halter_ads1293_select_rate(800, 3, &r), HALTER_OK);
    CHECK(r.r2 == 6 && r.r3 == 16);
    CHECK_EQ(r.period_ns, 3750000);
    CHECK_EQ(r.adcmax, 0xF30000);
    /* 250 SPS is not producible with a 4.096 MHz crystal (discrepancy A-1). */
    CHECK_EQ(halter_ads1293_select_rate(250, 1, &r), HALTER_ERR_UNSUPPORTED);
    CHECK_EQ(halter_ads1293_select_rate(200, 1, &r), HALTER_OK);
    CHECK_EQ(r.period_ns, 5000000);
    CHECK_EQ(halter_ads1293_select_rate(320, 1, &r), HALTER_OK);
    CHECK_EQ(r.adcmax, 0xC35000); /* R2 5, R3 16 */
    CHECK_EQ(halter_ads1293_select_rate(400, 1, &r), HALTER_OK);
    CHECK_EQ(halter_ads1293_select_rate(0, 1, &r), HALTER_ERR_ARG);
    CHECK_EQ(halter_ads1293_select_rate(800, 3, NULL), HALTER_ERR_ARG);
}

static void test_identify_and_defaults(void)
{
    setup();
    CHECK_EQ(halter_ads1293_identify(&g_bus), HALTER_OK);
    uint8_t v = 0;
    CHECK_EQ(halter_ads1293_read_reg(&g_bus, ADS1293_CONFIG, &v), HALTER_OK);
    CHECK_EQ(v, 0x02); /* standby at power-on */
    CHECK_EQ(halter_ads1293_read_reg(&g_bus, ADS1293_R3_RATE_CH1, &v), HALTER_OK);
    CHECK_EQ(v, 0x80);
    teardown();
}

static void test_no_response_detected(void)
{
    /* Like the bench board with an open MOSI joint: REVID reads 0x00. */
    setup();
    halter_ads1293_sim_set_no_response(g_sim, true);
    CHECK_EQ(halter_ads1293_identify(&g_bus), HALTER_ERR_FORMAT);
    halter_ads1293_config_t cfg;
    CHECK_EQ(halter_ads1293_default_config(&cfg), HALTER_OK);
    CHECK_EQ(halter_ads1293_configure_and_start(&g_bus, &cfg), HALTER_ERR_FORMAT);
    teardown();
}

static void test_configuration_registers(void)
{
    setup();
    start_default();
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_FLEX_CH1_CN), 0x0A); /* IN1+, IN2- */
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_CMDET_EN), 0x03);
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_RLD_CN), 0x03);
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_OSC_CN), 0x04);
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_AFE_SHDN_CN), 0x36);
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_R2_RATE), 0x04); /* R2 = 6 */
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_R3_RATE_CH1), 0x10); /* R3 = 16 */
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_DRDYB_SRC), 0x08);
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_CONFIG), 0x01);
    teardown();
}

static void test_bad_config_rejected(void)
{
    setup();
    halter_ads1293_config_t cfg;
    CHECK_EQ(halter_ads1293_default_config(&cfg), HALTER_OK);
    cfg.neg_in = cfg.pos_in;
    CHECK_EQ(halter_ads1293_configure_and_start(&g_bus, &cfg), HALTER_ERR_ARG);
    CHECK_EQ(halter_ads1293_default_config(&cfg), HALTER_OK);
    cfg.pos_in = 7;
    CHECK_EQ(halter_ads1293_configure_and_start(&g_bus, &cfg), HALTER_ERR_ARG);
    CHECK_EQ(halter_ads1293_default_config(&cfg), HALTER_OK);
    cfg.rate.r3 = 10;
    CHECK_EQ(halter_ads1293_configure_and_start(&g_bus, &cfg), HALTER_ERR_ARG);
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_CONFIG), 0x02); /* never started */
    teardown();
}

static void test_registers_locked_while_converting(void)
{
    setup();
    start_default();
    CHECK_EQ(halter_ads1293_write_reg(&g_bus, ADS1293_R3_RATE_CH1, 0x80), HALTER_OK);
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_R3_RATE_CH1), 0x10); /* ignored */
    /* Reconfiguring goes through standby first, so it works. */
    halter_ads1293_config_t cfg;
    CHECK_EQ(halter_ads1293_default_config(&cfg), HALTER_OK);
    CHECK_EQ(halter_ads1293_select_rate(400, 1, &cfg.rate), HALTER_OK);
    CHECK_EQ(halter_ads1293_configure_and_start(&g_bus, &cfg), HALTER_OK);
    CHECK_EQ(cfg.rate.r2, 4); /* 400 SPS = 102400 / (4 * 4 * 16) */
    CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_R2_RATE), 0x01); /* changed from 0x04 (R2 6) */
    teardown();
}

static void test_no_data_before_start_and_masking(void)
{
    setup();
    halter_ads1293_sim_advance_ns(g_sim, 1000000000ull);
    CHECK_EQ(halter_ads1293_sim_drdy_count(g_sim), 0);
    start_default();
    /* First 6 periods are masked: no DRDY until the 7th conversion. */
    halter_ads1293_sim_advance_ns(g_sim, 6ull * 3750000ull);
    CHECK_EQ(halter_ads1293_sim_drdy_count(g_sim), 0);
    halter_ads1293_sim_advance_ns(g_sim, 3750000ull);
    CHECK_EQ(halter_ads1293_sim_drdy_count(g_sim), 1);
    teardown();
}

static void test_output_rate_exact(void)
{
    setup();
    start_default();
    halter_ads1293_sim_advance_ns(g_sim, 6ull * 3750000ull); /* masked startup */
    halter_ads1293_sim_advance_ns(g_sim, 3000000000ull);     /* 3 s at 800/3 Hz = 800 */
    CHECK_EQ(halter_ads1293_sim_drdy_count(g_sim), 800);
    halter_ads1293_sim_advance_ns(g_sim, 30000000000ull);    /* drift check over 30 s */
    CHECK_EQ(halter_ads1293_sim_drdy_count(g_sim), 8800);
    teardown();
}

static void test_read_samples_match_and_map(void)
{
    setup();
    start_default();
    halter_ads1293_sim_advance_ns(g_sim, 6ull * 3750000ull);
    for (uint32_t n = 0; n < 2000; n++) {
        halter_ads1293_sim_advance_ns(g_sim, 3750000ull);
        CHECK(halter_ads1293_sim_data_pending(g_sim));
        uint32_t code = 0;
        CHECK_EQ(halter_ads1293_read_ch1(&g_bus, &code), HALTER_OK);
        CHECK_EQ(code, halter_ads1293_sim_code_for(g_sim, n));
        CHECK(!halter_ads1293_sim_data_pending(g_sim));
        int32_t raw = 0;
        CHECK_EQ(halter_ads1293_code_to_raw24(code, 0xF30000, &raw), HALTER_OK);
        CHECK_EQ((uint32_t)(raw + 0x798000), code); /* lossless offset */
    }
    CHECK_EQ(halter_ads1293_sim_overruns(g_sim), 0);
    teardown();
}

static void test_zero_input_maps_to_zero(void)
{
    int32_t raw = -1;
    CHECK_EQ(halter_ads1293_code_to_raw24(0x798000, 0xF30000, &raw), HALTER_OK);
    CHECK_EQ(raw, 0);
    CHECK_EQ(halter_ads1293_code_to_raw24(0, 0xF30000, &raw), HALTER_OK);
    CHECK_EQ((uint32_t)raw, (uint32_t)-0x798000);
    CHECK_EQ(halter_ads1293_code_to_raw24(0xF30000, 0xF30000, &raw), HALTER_OK);
    CHECK_EQ(raw, 0x798000);
    /* Above full scale: rejected, never clipped. */
    CHECK_EQ(halter_ads1293_code_to_raw24(0xF30001, 0xF30000, &raw), HALTER_ERR_FORMAT);
    CHECK_EQ(halter_ads1293_code_to_raw24(0xFFFFFF, 0xF30000, &raw), HALTER_ERR_FORMAT);
    CHECK_EQ(halter_ads1293_code_to_raw24(1, 0xF30001, &raw), HALTER_ERR_ARG);
}

static void test_missed_reads_counted(void)
{
    /* The firmware is late: the DRDY counter keeps counting, data is overwritten. */
    setup();
    start_default();
    halter_ads1293_sim_advance_ns(g_sim, 7ull * 3750000ull);
    uint32_t code = 0;
    CHECK_EQ(halter_ads1293_read_ch1(&g_bus, &code), HALTER_OK); /* sample 0 read */
    halter_ads1293_sim_advance_ns(g_sim, 4ull * 3750000ull);    /* 4 more, none read */
    CHECK_EQ(halter_ads1293_sim_drdy_count(g_sim), 5);
    CHECK_EQ(halter_ads1293_sim_overruns(g_sim), 3);
    CHECK_EQ(halter_ads1293_read_ch1(&g_bus, &code), HALTER_OK);
    CHECK_EQ(code, halter_ads1293_sim_code_for(g_sim, 4)); /* latest, not a fabricated one */
    /* D-7: missed = DRDY pulses - samples read. */
    CHECK_EQ(halter_ads1293_sim_drdy_count(g_sim) - 2u, 3);
    teardown();
}

static void test_error_registers(void)
{
    setup();
    start_default();
    halter_ads1293_errors_t e;
    halter_ads1293_sim_advance_ns(g_sim, 10ull * 3750000ull);
    CHECK_EQ(halter_ads1293_read_errors(&g_bus, &e), HALTER_OK);
    CHECK(e.lod_inputs == 0 && e.status == 0);

    halter_ads1293_sim_set_lead_off(g_sim, 0x02); /* IN2 off */
    halter_ads1293_sim_advance_ns(g_sim, 3750000ull);
    CHECK_EQ(halter_ads1293_read_errors(&g_bus, &e), HALTER_OK);
    CHECK_EQ(e.lod_inputs, 0x02);
    CHECK(e.status & ADS1293_ERR_LEADOFF);

    /* Persisting condition: ERROR_LOD re-latches, ERROR_STATUS reports only new errors. */
    halter_ads1293_sim_advance_ns(g_sim, 3750000ull);
    CHECK_EQ(halter_ads1293_read_errors(&g_bus, &e), HALTER_OK);
    CHECK_EQ(e.lod_inputs, 0x02);
    CHECK_EQ(e.status & ADS1293_ERR_LEADOFF, 0);

    halter_ads1293_sim_set_lead_off(g_sim, 0);
    halter_ads1293_sim_set_out_of_range(g_sim, true);
    halter_ads1293_sim_advance_ns(g_sim, 3750000ull);
    CHECK_EQ(halter_ads1293_read_errors(&g_bus, &e), HALTER_OK);
    CHECK_EQ(e.lod_inputs, 0);
    CHECK(e.status & ADS1293_ERR_CH1);
    teardown();
}

static void test_out_of_range_code_rejected(void)
{
    setup();
    start_default();
    halter_ads1293_sim_force_code(g_sim, true, 0xFFFFFF);
    halter_ads1293_sim_advance_ns(g_sim, 7ull * 3750000ull);
    uint32_t code = 0;
    int32_t raw = 0;
    CHECK_EQ(halter_ads1293_read_ch1(&g_bus, &code), HALTER_OK);
    CHECK_EQ(code, 0xFFFFFF);
    CHECK_EQ(halter_ads1293_code_to_raw24(code, 0xF30000, &raw), HALTER_ERR_FORMAT);
    teardown();
}

static void test_builtin_test_signals(void)
{
    /* Expected codes at ADCMAX 0xF30000: zero 0x798000, +/- 7/48 x ADCMAX = 0x237000 (2,322,432). */
    CHECK_EQ(halter_ads1293_test_code(HALTER_ADS1293_TEST_ZERO, 0xF30000), 0x798000);
    CHECK_EQ(halter_ads1293_test_code(HALTER_ADS1293_TEST_POSITIVE, 0xF30000), 0x9CF000);
    CHECK_EQ(halter_ads1293_test_code(HALTER_ADS1293_TEST_NEGATIVE, 0xF30000), 0x561000);
    static const uint8_t modes[] = {HALTER_ADS1293_TEST_POSITIVE, HALTER_ADS1293_TEST_NEGATIVE,
                                    HALTER_ADS1293_TEST_ZERO};
    for (size_t i = 0; i < 3; i++) {
        setup();
        halter_ads1293_config_t cfg;
        CHECK_EQ(halter_ads1293_default_config(&cfg), HALTER_OK);
        cfg.test_signal = modes[i];
        CHECK_EQ(halter_ads1293_configure_and_start(&g_bus, &cfg), HALTER_OK);
        CHECK_EQ(halter_ads1293_sim_peek(g_sim, ADS1293_FLEX_CH1_CN), (uint8_t)((modes[i] << 6) | 0x0A));
        halter_ads1293_sim_advance_ns(g_sim, 7ull * 3750000ull);
        uint32_t code = 0;
        CHECK_EQ(halter_ads1293_read_ch1(&g_bus, &code), HALTER_OK);
        CHECK_EQ(code, halter_ads1293_test_code(modes[i], 0xF30000));
        teardown();
    }
    setup();
    halter_ads1293_config_t cfg;
    CHECK_EQ(halter_ads1293_default_config(&cfg), HALTER_OK);
    cfg.test_signal = 4;
    CHECK_EQ(halter_ads1293_configure_and_start(&g_bus, &cfg), HALTER_ERR_ARG);
    teardown();
}

static void test_stop_halts_conversions(void)
{
    setup();
    start_default();
    halter_ads1293_sim_advance_ns(g_sim, 20ull * 3750000ull);
    uint32_t before = halter_ads1293_sim_drdy_count(g_sim);
    CHECK_EQ(halter_ads1293_stop(&g_bus), HALTER_OK);
    halter_ads1293_sim_advance_ns(g_sim, 1000000000ull);
    CHECK_EQ(halter_ads1293_sim_drdy_count(g_sim), before);
    teardown();
}

int main(void)
{
    RUN(test_rate_selection);
    RUN(test_identify_and_defaults);
    RUN(test_no_response_detected);
    RUN(test_configuration_registers);
    RUN(test_bad_config_rejected);
    RUN(test_registers_locked_while_converting);
    RUN(test_no_data_before_start_and_masking);
    RUN(test_output_rate_exact);
    RUN(test_read_samples_match_and_map);
    RUN(test_zero_input_maps_to_zero);
    RUN(test_missed_reads_counted);
    RUN(test_error_registers);
    RUN(test_out_of_range_code_rejected);
    RUN(test_builtin_test_signals);
    RUN(test_stop_halts_conversions);
    return TEST_RESULT();
}

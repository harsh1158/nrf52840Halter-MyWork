/*
 * ADS1293 bench test on hardware (WBS 5.1 step 2). Writes ADS1293 registers only;
 * nothing is stored on the NAND. Built only with CONFIG_HALTER_AFE_BENCH=y.
 *
 * For each built-in test signal (zero, positive, negative): configure one lead at
 * 266.67 SPS with the test signal on channel 1, count DRDY interrupts for 3 s
 * (expect 800), read 266 samples and compare with the datasheet's expected code
 * (SNAS602C eq. 2/3), read the error registers, stop. No electrodes needed.
 */
#include <stdlib.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "halter/afe/ads1293.h"

LOG_MODULE_REGISTER(afe_bench, LOG_LEVEL_INF);

#define AFE_NODE DT_NODELABEL(afe0)
#define SAMPLES 266
/* Self-test criteria. The datasheet gives no accuracy for VTEST (= VREF/12, "not a gain
 * calibration"), so magnitude is checked to +/-5% and the measured deviation is reported. */
#define MAG_TOL_PERMILLE 50
#define ZERO_TOL 2000 /* codes, about 0.1% of the test step */
#define SYM_TOL_PERMILLE 5 /* |pos| vs |neg| */

static const struct spi_dt_spec afe = SPI_DT_SPEC_GET(AFE_NODE, SPI_WORD_SET(8) | SPI_TRANSFER_MSB, 0);
static const struct gpio_dt_spec drdy = GPIO_DT_SPEC_GET(AFE_NODE, drdy_gpios);
static const struct gpio_dt_spec rst = GPIO_DT_SPEC_GET(AFE_NODE, reset_gpios);
static struct gpio_callback g_cb;
static atomic_t g_drdy_count;
static K_SEM_DEFINE(g_drdy_sem, 0, 1);

static halter_status_t bus_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    ARG_UNUSED(ctx);
    const struct spi_buf tb = {.buf = (void *)tx, .len = len};
    const struct spi_buf rb = {.buf = rx, .len = len};
    const struct spi_buf_set ts = {.buffers = &tb, .count = 1};
    const struct spi_buf_set rs = {.buffers = &rb, .count = 1};
    return spi_transceive_dt(&afe, &ts, &rs) == 0 ? HALTER_OK : HALTER_ERR_IO;
}

static void drdy_isr(const struct device *d, struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(d);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);
    atomic_inc(&g_drdy_count);
    k_sem_give(&g_drdy_sem);
}

static int32_t g_mean[4];

static int run_mode(const halter_afe_bus_t *bus, uint8_t mode, const char *name)
{
    halter_ads1293_config_t cfg;
    (void)halter_ads1293_default_config(&cfg);
    cfg.test_signal = mode;
    uint32_t expect = halter_ads1293_test_code(mode, cfg.rate.adcmax);
    halter_status_t s = halter_ads1293_configure_and_start(bus, &cfg);
    if (s != HALTER_OK) {
        LOG_ERR("%s: configure failed (%d): register read-back mismatch?", name, s);
        return -EIO;
    }
    k_msleep(200); /* crystal start-up and the 6 masked periods */

    atomic_set(&g_drdy_count, 0);
    int64_t t0 = k_uptime_get();
    k_msleep(3000);
    uint32_t edges = (uint32_t)atomic_get(&g_drdy_count);
    int64_t ms = k_uptime_get() - t0;

    int32_t min = INT32_MAX, max = INT32_MIN;
    int64_t sum = 0;
    uint32_t bad = 0, timeouts = 0;
    for (int i = 0; i < SAMPLES; i++) {
        k_sem_reset(&g_drdy_sem);
        if (k_sem_take(&g_drdy_sem, K_MSEC(20)) != 0) {
            timeouts++;
            continue;
        }
        uint32_t code = 0;
        int32_t raw = 0;
        if (halter_ads1293_read_ch1(bus, &code) != HALTER_OK ||
            halter_ads1293_code_to_raw24(code, cfg.rate.adcmax, &raw) != HALTER_OK) {
            bad++;
            continue;
        }
        min = raw < min ? raw : min;
        max = raw > max ? raw : max;
        sum += raw;
        int32_t dev = (int32_t)code - (int32_t)expect;
        int32_t step = (int32_t)expect - (int32_t)(cfg.rate.adcmax / 2u);
        int32_t lim = mode == HALTER_ADS1293_TEST_ZERO ? ZERO_TOL : abs(step) / 1000 * MAG_TOL_PERMILLE;
        if (abs(dev) > lim) {
            bad++;
        }
    }
    halter_ads1293_errors_t err = {0};
    (void)halter_ads1293_read_errors(bus, &err);
    (void)halter_ads1293_stop(bus);

    uint32_t n = SAMPLES - timeouts;
    int32_t mean = n ? (int32_t)(sum / (int64_t)n) : 0;
    int32_t exp_raw = (int32_t)expect - (int32_t)(cfg.rate.adcmax / 2u);
    g_mean[mode] = mean;
    int32_t dev_ppm = exp_raw != 0 ? (int32_t)(((int64_t)(mean - exp_raw) * 1000000) / exp_raw) : 0;
    bool ok = timeouts == 0u && bad == 0u && edges >= 795u && edges <= 805u;
    LOG_INF("%s: DRDY %u in %lld ms (%u.%02u SPS, expect 266.67) | %u samples: min %d max %d "
            "mean %d (expect %d, diff %d = %d ppm) | out of tolerance %u, timeouts %u | ERROR_LOD 0x%02x "
            "ERROR_STATUS 0x%02x -> %s",
            name, edges, ms, (unsigned)(edges * 1000u / (uint32_t)ms),
            (unsigned)((edges * 100000u / (uint32_t)ms) % 100u), n, min, max, mean, exp_raw,
            mean - exp_raw, dev_ppm, bad, timeouts, err.lod_inputs, err.status, ok ? "PASS" : "FAIL");
    k_msleep(20);
    return ok ? 0 : -EIO;
}

int halter_afe_bench(void)
{
    halter_afe_bus_t bus = {.xfer = bus_xfer, .ctx = NULL};
    if (!spi_is_ready_dt(&afe) || !gpio_is_ready_dt(&drdy) || !gpio_is_ready_dt(&rst)) {
        return -ENODEV;
    }
    (void)gpio_pin_configure_dt(&rst, GPIO_OUTPUT_ACTIVE);
    k_msleep(1);
    (void)gpio_pin_set_dt(&rst, 0);
    k_msleep(10);
    (void)gpio_pin_configure_dt(&drdy, GPIO_INPUT);
    gpio_init_callback(&g_cb, drdy_isr, BIT(drdy.pin));
    (void)gpio_add_callback(drdy.port, &g_cb);
    (void)gpio_pin_interrupt_configure_dt(&drdy, GPIO_INT_EDGE_TO_ACTIVE);

    if (halter_ads1293_identify(&bus) != HALTER_OK) {
        LOG_ERR("ADS1293 not identified");
        return -ENODEV;
    }
    int fails = 0;
    fails += run_mode(&bus, HALTER_ADS1293_TEST_ZERO, "zero") != 0;
    fails += run_mode(&bus, HALTER_ADS1293_TEST_POSITIVE, "positive") != 0;
    fails += run_mode(&bus, HALTER_ADS1293_TEST_NEGATIVE, "negative") != 0;
    /* Symmetry: |positive - zero| vs |zero - negative|. */
    int32_t up = g_mean[HALTER_ADS1293_TEST_POSITIVE] - g_mean[HALTER_ADS1293_TEST_ZERO];
    int32_t dn = g_mean[HALTER_ADS1293_TEST_ZERO] - g_mean[HALTER_ADS1293_TEST_NEGATIVE];
    int32_t asym = (int32_t)(((int64_t)(up - dn) * 1000) / (up != 0 ? up : 1));
    bool sym_ok = abs(asym) <= SYM_TOL_PERMILLE;
    LOG_INF("symmetry: +step %d, -step %d, asymmetry %d permille -> %s", up, dn, asym,
            sym_ok ? "PASS" : "FAIL");
    fails += sym_ok ? 0 : 1;
    LOG_INF("AFE bench: %s", fails == 0 ? "PASS" : "FAIL");
    return fails == 0 ? 0 : -EIO;
}

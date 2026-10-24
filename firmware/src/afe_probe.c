/*
 * Read-only ADS1293 bring-up probe (WBS 5.1 step 1).
 *
 * Pulses RSTB, then reads REVID and registers with documented power-on
 * defaults (TI SNAS602C Table 9). No register is written: the clock is not
 * started and no input is routed, so nothing is acquired.
 * SPI frame: command byte (bit 7 = 1 for read, bits 6..0 address), data byte.
 */
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(afe_probe, LOG_LEVEL_INF);

#define AFE_NODE DT_NODELABEL(afe0)
#define READ_BIT 0x80u
#define REG_REVID 0x40u
#define EXPECT_REVID 0x01u

static const struct spi_dt_spec afe = SPI_DT_SPEC_GET(AFE_NODE, SPI_WORD_SET(8) | SPI_TRANSFER_MSB, 0);
static const struct gpio_dt_spec drdy = GPIO_DT_SPEC_GET(AFE_NODE, drdy_gpios);
static const struct gpio_dt_spec rst = GPIO_DT_SPEC_GET(AFE_NODE, reset_gpios);

static int read_reg(uint8_t addr, uint8_t *val)
{
    uint8_t tx[2] = {(uint8_t)(READ_BIT | addr), 0x00};
    uint8_t rx[2] = {0};
    const struct spi_buf tb = {.buf = tx, .len = 2};
    const struct spi_buf rb = {.buf = rx, .len = 2};
    const struct spi_buf_set ts = {.buffers = &tb, .count = 1};
    const struct spi_buf_set rs = {.buffers = &rb, .count = 1};
    int rc = spi_transceive_dt(&afe, &ts, &rs);
    *val = rx[1];
    return rc;
}

/* Raw 2-byte read with a given SPI configuration: both received bytes. */
static int raw_read(uint8_t addr, uint32_t freq, uint16_t mode_bits, uint8_t rx[2])
{
    struct spi_dt_spec spec = afe;
    spec.config.frequency = freq;
    spec.config.operation = SPI_WORD_SET(8) | SPI_TRANSFER_MSB | mode_bits;
    uint8_t tx[2] = {(uint8_t)(READ_BIT | addr), 0x00};
    const struct spi_buf tb = {.buf = tx, .len = 2};
    const struct spi_buf rb = {.buf = rx, .len = 2};
    const struct spi_buf_set ts = {.buffers = &tb, .count = 1};
    const struct spi_buf_set rs = {.buffers = &rb, .count = 1};
    return spi_transceive_dt(&spec, &ts, &rs);
}

/* Read-only diagnostics when REVID fails. No register is written. */
static void diagnostics(void)
{
    /* 1. DRDYB driven by a powered, out-of-reset chip? It should not follow the pull. */
    (void)gpio_pin_configure_dt(&drdy, GPIO_INPUT | GPIO_PULL_UP);
    k_msleep(2);
    int up = gpio_pin_get_raw(drdy.port, drdy.pin);
    (void)gpio_pin_configure_dt(&drdy, GPIO_INPUT | GPIO_PULL_DOWN);
    k_msleep(2);
    int down = gpio_pin_get_raw(drdy.port, drdy.pin);
    (void)gpio_pin_configure_dt(&drdy, GPIO_INPUT);
    LOG_INF("diag DRDYB P0.02: with pull-up %d, with pull-down %d -> %s", up, down,
            (up == 1 && down == 1) ? "driven high (chip powered, idle)"
            : (up == 0 && down == 0) ? "driven low (or shorted to GND)"
                                     : "follows the pull (not driven: chip unpowered, in reset, or pin open)");

    /* 2./3. REVID and default registers at two clocks and two SPI modes, raw bytes. */
    static const uint32_t freqs[] = {125000, 1000000};
    static const uint16_t modes[] = {0, SPI_MODE_CPOL | SPI_MODE_CPHA};
    for (size_t f = 0; f < ARRAY_SIZE(freqs); f++) {
        for (size_t m = 0; m < ARRAY_SIZE(modes); m++) {
            uint8_t r1[2] = {0}, r2[2] = {0}, r3[2] = {0};
            (void)raw_read(REG_REVID, freqs[f], modes[m], r1);
            (void)raw_read(0x00, freqs[f], modes[m], r2);      /* CONFIG, default 0x02 */
            (void)raw_read(0x1F, freqs[f], modes[m], r3);      /* DIGO_STRENGTH, default 0x03 */
            LOG_INF("diag %u Hz mode %u: REVID [%02x %02x] CONFIG [%02x %02x] DIGO [%02x %02x]",
                    freqs[f], m == 0 ? 0u : 3u, r1[0], r1[1], r2[0], r2[1], r3[0], r3[1]);
            k_msleep(2);
        }
    }

    /* 4. Fresh reset pulse and a longer wait (crystal start-up is up to 15 ms). */
    (void)gpio_pin_set_dt(&rst, 1);
    k_msleep(5);
    (void)gpio_pin_set_dt(&rst, 0);
    k_msleep(50);
    uint8_t r[2] = {0};
    (void)raw_read(REG_REVID, 125000, 0, r);
    LOG_INF("diag after 5 ms reset + 50 ms wait: REVID [%02x %02x]", r[0], r[1]);
    LOG_INF("diag hint: second byte is the register value; all 00 = MISO stuck low or chip not "
            "driving SDO; all ff = MISO floating high; other values = wiring/mode issue");
}

/* Power-on defaults from the register map (R/W registers with a documented value). */
static const struct {
    uint8_t addr;
    uint8_t def;
    const char *name;
} k_defaults[] = {
    {0x00, 0x02, "CONFIG"},       {0x06, 0x08, "LOD_CN"},        {0x12, 0x00, "OSC_CN"},
    {0x17, 0x01, "AFE_PACE_CN"},  {0x1F, 0x03, "DIGO_STRENGTH"}, {0x21, 0x08, "R2_RATE"},
    {0x22, 0x80, "R3_RATE_CH1"},  {0x23, 0x80, "R3_RATE_CH2"},   {0x24, 0x80, "R3_RATE_CH3"},
    {0x28, 0x40, "SYNCB_CN"},     {0x2E, 0x33, "ALARM_FILTER"},
};

int halter_afe_probe(void)
{
    int problems = 0;
    if (!spi_is_ready_dt(&afe) || !gpio_is_ready_dt(&drdy) || !gpio_is_ready_dt(&rst)) {
        LOG_ERR("AFE bus or GPIO not ready");
        return -ENODEV;
    }
    (void)gpio_pin_configure_dt(&drdy, GPIO_INPUT);
    (void)gpio_pin_configure_dt(&rst, GPIO_OUTPUT_ACTIVE); /* RSTB low */
    k_msleep(1);
    (void)gpio_pin_set_dt(&rst, 0); /* release */
    k_msleep(10);

    uint8_t rev = 0;
    int rc = read_reg(REG_REVID, &rev);
    LOG_INF("REVID: 0x%02x (expect 0x%02x), rc %d", rev, EXPECT_REVID, rc);
    if (rc != 0 || rev == 0x00u || rev == 0xFFu) {
        LOG_ERR("no response from ADS1293: running read-only diagnostics");
        diagnostics();
        return -ENODEV;
    }
    if (rev != EXPECT_REVID) {
        LOG_WRN("REVID differs from datasheet value");
        problems++;
    }

    for (size_t i = 0; i < ARRAY_SIZE(k_defaults); i++) {
        uint8_t v = 0;
        rc = read_reg(k_defaults[i].addr, &v);
        bool ok = rc == 0 && v == k_defaults[i].def;
        LOG_INF("  0x%02x %-14s = 0x%02x (default 0x%02x) %s", k_defaults[i].addr,
                k_defaults[i].name, v, k_defaults[i].def, ok ? "ok" : "MISMATCH");
        problems += ok ? 0 : 1;
        k_msleep(2);
    }

    /* DRDYB idles high (inactive) while the clock is not started. */
    int level = gpio_pin_get_raw(drdy.port, drdy.pin);
    LOG_INF("DRDYB pin raw level: %d (expect 1 = idle, no conversions)", level);
    if (level != 1) {
        problems++;
    }
    LOG_INF("AFE probe: %s", problems == 0 ? "PASS" : "CHECK WARNINGS");
    return problems == 0 ? 0 : -EIO;
}

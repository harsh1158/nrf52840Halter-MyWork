#include "halter/afe/ads1293.h"

#include <string.h>

/* SNAS602C Table 8 (fS = 102.4 kHz, R1 = 4): ECG ADCMAX depends on R2 and whether R3 is 6 or 12. */
static const uint8_t k_r2[] = {4, 5, 6, 8};
static const uint8_t k_r2_bits[] = {0x01, 0x02, 0x04, 0x08};
static const uint8_t k_r3[] = {4, 6, 8, 12, 16, 32, 64, 128};

static uint32_t adcmax_for(uint8_t r2, uint8_t r3)
{
    bool odd = r3 == 6u || r3 == 12u;
    switch (r2) {
    case 4:
        return odd ? 0xF30000u : 0x800000u;
    case 5:
        return odd ? 0xB964F0u : 0xC35000u;
    case 6:
        return odd ? 0xE6A900u : 0xF30000u;
    default: /* 8 */
        return odd ? 0xF30000u : 0x800000u;
    }
}

static uint8_t r2_bits(uint8_t r2)
{
    for (size_t i = 0; i < sizeof(k_r2); i++) {
        if (k_r2[i] == r2) {
            return k_r2_bits[i];
        }
    }
    return 0;
}

static uint8_t r3_bits(uint8_t r3)
{
    for (size_t i = 0; i < sizeof(k_r3); i++) {
        if (k_r3[i] == r3) {
            return (uint8_t)(1u << i);
        }
    }
    return 0;
}

halter_status_t halter_ads1293_select_rate(uint32_t rate_num, uint32_t rate_den,
                                           halter_ads1293_rate_t *out)
{
    if (out == NULL || rate_num == 0u || rate_den == 0u) {
        return HALTER_ERR_ARG;
    }
    /* ODR = fS / (R1 R2 R3) = rate_num / rate_den  <=>  fS * den == R1 R2 R3 * num. */
    for (size_t i = 0; i < sizeof(k_r2); i++) {
        for (size_t j = 0; j < sizeof(k_r3); j++) {
            uint64_t n = 4u * (uint64_t)k_r2[i] * k_r3[j];
            if ((uint64_t)ADS1293_FS_LOW_HZ * rate_den == n * rate_num) {
                out->r2 = k_r2[i];
                out->r3 = k_r3[j];
                out->period_ns = (uint32_t)((1000000000ull * n) / ADS1293_FS_LOW_HZ);
                out->adcmax = adcmax_for(k_r2[i], k_r3[j]);
                return HALTER_OK;
            }
        }
    }
    return HALTER_ERR_UNSUPPORTED;
}

halter_status_t halter_ads1293_default_config(halter_ads1293_config_t *cfg)
{
    if (cfg == NULL) {
        return HALTER_ERR_ARG;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->pos_in = 1;
    cfg->neg_in = 2;
    cfg->rld_in = 3;
    return halter_ads1293_select_rate(800, 3, &cfg->rate); /* 266.67 SPS, D-9 */
}

halter_status_t halter_ads1293_read_reg(const halter_afe_bus_t *bus, uint8_t addr, uint8_t *val)
{
    if (bus == NULL || val == NULL || addr > 0x7Fu) {
        return HALTER_ERR_ARG;
    }
    const uint8_t tx[2] = {(uint8_t)(ADS1293_READ | addr), 0x00};
    uint8_t rx[2] = {0};
    halter_status_t s = bus->xfer(bus->ctx, tx, rx, sizeof(tx));
    *val = rx[1];
    return s;
}

halter_status_t halter_ads1293_write_reg(const halter_afe_bus_t *bus, uint8_t addr, uint8_t val)
{
    if (bus == NULL || addr > 0x7Fu) {
        return HALTER_ERR_ARG;
    }
    const uint8_t tx[2] = {addr, val};
    uint8_t rx[2];
    return bus->xfer(bus->ctx, tx, rx, sizeof(tx));
}

halter_status_t halter_ads1293_identify(const halter_afe_bus_t *bus)
{
    uint8_t rev = 0;
    halter_status_t s = halter_ads1293_read_reg(bus, ADS1293_REVID, &rev);
    if (s != HALTER_OK) {
        return s;
    }
    return rev == ADS1293_REVID_EXPECTED ? HALTER_OK : HALTER_ERR_FORMAT;
}

static bool input_ok(uint8_t in, bool allow_none)
{
    return (allow_none && in == 0u) || (in >= 1u && in <= 6u);
}

halter_status_t halter_ads1293_configure_and_start(const halter_afe_bus_t *bus,
                                                   const halter_ads1293_config_t *cfg)
{
    if (bus == NULL || cfg == NULL || !input_ok(cfg->pos_in, false) ||
        !input_ok(cfg->neg_in, false) || !input_ok(cfg->rld_in, true) ||
        cfg->pos_in == cfg->neg_in || cfg->test_signal > HALTER_ADS1293_TEST_ZERO ||
        r2_bits(cfg->rate.r2) == 0u ||
        r3_bits(cfg->rate.r3) == 0u) {
        return HALTER_ERR_ARG;
    }
    /* Order: stop and stay in standby; route and configure; start clock; start conversion. */
    const struct {
        uint8_t addr;
        uint8_t val;
    } seq[] = {
        {ADS1293_CONFIG, ADS1293_CONFIG_STANDBY},
        {ADS1293_FLEX_CH1_CN, (uint8_t)((cfg->test_signal << 6) | (cfg->pos_in << 3) | cfg->neg_in)},
        {ADS1293_CMDET_EN, (uint8_t)((1u << (cfg->pos_in - 1u)) | (1u << (cfg->neg_in - 1u)))},
        {ADS1293_RLD_CN, cfg->rld_in},
        {ADS1293_OSC_CN, ADS1293_OSC_STRTCLK}, /* crystal oscillator, clock to digital */
        {ADS1293_AFE_RES, 0x00},               /* fS = 102.4 kHz (Table 8) */
        {ADS1293_AFE_SHDN_CN, ADS1293_SHDN_CH2_CH3},
        {ADS1293_R1_RATE, 0x00},               /* R1 = 4 */
        {ADS1293_R2_RATE, r2_bits(cfg->rate.r2)},
        {ADS1293_R3_RATE_CH1, r3_bits(cfg->rate.r3)},
        {ADS1293_DRDYB_SRC, ADS1293_DRDYB_SRC_CH1_ECG},
        {ADS1293_CH_CNFG, ADS1293_CH_CNFG_E1_EN},
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        halter_status_t s = halter_ads1293_write_reg(bus, seq[i].addr, seq[i].val);
        if (s != HALTER_OK) {
            return s;
        }
    }
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        uint8_t v = 0;
        halter_status_t s = halter_ads1293_read_reg(bus, seq[i].addr, &v);
        if (s != HALTER_OK) {
            return s;
        }
        if (v != seq[i].val) {
            return HALTER_ERR_FORMAT; /* configuration did not stick: do not start */
        }
    }
    return halter_ads1293_write_reg(bus, ADS1293_CONFIG, ADS1293_CONFIG_START_CON);
}

uint32_t halter_ads1293_test_code(uint8_t test_signal, uint32_t adcmax)
{
    /* ADCOUT = (+-3.5 x VTEST / (2 x VREF) + 1/2) x ADCMAX, VTEST/VREF = 1/12:
     * offset = 3.5/24 x ADCMAX = 7/48 x ADCMAX. */
    uint32_t half = adcmax / 2u;
    uint32_t off = (uint32_t)(((uint64_t)adcmax * 7u + 24u) / 48u);
    switch (test_signal) {
    case HALTER_ADS1293_TEST_POSITIVE:
        return half + off;
    case HALTER_ADS1293_TEST_NEGATIVE:
        return half - off;
    default:
        return half;
    }
}

halter_status_t halter_ads1293_stop(const halter_afe_bus_t *bus)
{
    return halter_ads1293_write_reg(bus, ADS1293_CONFIG, ADS1293_CONFIG_STANDBY);
}

halter_status_t halter_ads1293_read_ch1(const halter_afe_bus_t *bus, uint32_t *code)
{
    if (bus == NULL || code == NULL) {
        return HALTER_ERR_ARG;
    }
    const uint8_t tx[4] = {(uint8_t)(ADS1293_READ | ADS1293_DATA_CH1_ECG), 0, 0, 0};
    uint8_t rx[4] = {0};
    halter_status_t s = bus->xfer(bus->ctx, tx, rx, sizeof(tx));
    *code = ((uint32_t)rx[1] << 16) | ((uint32_t)rx[2] << 8) | rx[3];
    return s;
}

halter_status_t halter_ads1293_code_to_raw24(uint32_t code, uint32_t adcmax, int32_t *raw)
{
    if (raw == NULL || adcmax == 0u || adcmax > 0xFFFFFFu || (adcmax & 1u) != 0u) {
        return HALTER_ERR_ARG;
    }
    if (code > adcmax) {
        return HALTER_ERR_FORMAT;
    }
    *raw = (int32_t)code - (int32_t)(adcmax / 2u);
    return HALTER_OK;
}

halter_status_t halter_ads1293_read_errors(const halter_afe_bus_t *bus,
                                           halter_ads1293_errors_t *err)
{
    if (bus == NULL || err == NULL) {
        return HALTER_ERR_ARG;
    }
    /* ERROR_LOD and ERROR_STATUS are adjacent: one auto-increment read. */
    const uint8_t tx[3] = {(uint8_t)(ADS1293_READ | ADS1293_ERROR_LOD), 0, 0};
    uint8_t rx[3] = {0};
    halter_status_t s = bus->xfer(bus->ctx, tx, rx, sizeof(tx));
    err->lod_inputs = (uint8_t)(rx[1] & 0x3Fu);
    err->status = rx[2];
    return s;
}

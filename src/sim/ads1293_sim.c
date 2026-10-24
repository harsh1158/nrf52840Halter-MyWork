#include "halter/sim/ads1293_sim.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define NREG 0x80u
#define VREF_V 2.4

struct halter_ads1293_sim {
    uint8_t reg[NREG];
    uint64_t now_ns;
    uint64_t next_tick;     /* modulator tick of the next conversion */
    bool running;
    uint32_t masked_left;   /* conversions still masked after start */
    uint32_t conv_index;    /* unmasked conversions produced */
    uint32_t drdy_count;
    uint32_t overruns;
    bool pending;
    uint32_t latched_code;
    uint8_t lead_off;
    bool out_of_range;
    bool force;
    uint32_t forced_code;
    bool no_response;
    uint8_t prev_status_cond;
};

static const struct {
    uint8_t addr;
    uint8_t val;
} k_defaults[] = {
    {0x00, 0x02}, {0x06, 0x08}, {0x17, 0x01}, {0x1F, 0x03}, {0x21, 0x08}, {0x22, 0x80},
    {0x23, 0x80}, {0x24, 0x80}, {0x28, 0x40}, {0x2D, 0x09}, {0x2E, 0x33}, {0x40, 0x01},
};

static bool read_only(uint8_t a)
{
    return (a >= 0x18u && a <= 0x1Eu) || (a >= 0x30u && a <= 0x3Fu) || a == 0x40u || a == 0x50u ||
           (a >= 0x2Bu && a <= 0x2Du);
}

static bool locked_while_converting(uint8_t a)
{
    return a == 0x11u || a == 0x12u || a == 0x13u || (a >= 0x21u && a <= 0x29u);
}

static bool one_bit(uint8_t v)
{
    return v != 0u && (v & (uint8_t)(v - 1u)) == 0u;
}

static unsigned bit_index(uint8_t v)
{
    unsigned i = 0;
    while ((v >> i) != 1u) {
        i++;
    }
    return i;
}

static uint32_t fs_hz(const halter_ads1293_sim_t *s)
{
    return (s->reg[ADS1293_AFE_RES] & ADS1293_AFE_RES_FS_HIGH_CH1) ? 204800u : 102400u;
}

static uint32_t decimation(const halter_ads1293_sim_t *s)
{
    static const uint32_t r2v[] = {4, 5, 6, 8};
    static const uint32_t r3v[] = {4, 6, 8, 12, 16, 32, 64, 128};
    uint32_t r1 = (s->reg[ADS1293_R1_RATE] & 0x01u) ? 2u : 4u;
    uint32_t r2 = r2v[bit_index(s->reg[ADS1293_R2_RATE]) % 4u];
    uint32_t r3 = r3v[bit_index(s->reg[ADS1293_R3_RATE_CH1]) % 8u];
    return r1 * r2 * r3;
}

static uint32_t adcmax(const halter_ads1293_sim_t *s)
{
    /* Same table as the driver (fS 102.4 kHz, R1 = 4); good enough for the model. */
    static const uint32_t r2v[] = {4, 5, 6, 8};
    static const uint32_t r3v[] = {4, 6, 8, 12, 16, 32, 64, 128};
    uint32_t r2 = r2v[bit_index(s->reg[ADS1293_R2_RATE]) % 4u];
    uint32_t r3 = r3v[bit_index(s->reg[ADS1293_R3_RATE_CH1]) % 8u];
    bool odd = r3 == 6u || r3 == 12u;
    switch (r2) {
    case 4:
        return odd ? 0xF30000u : 0x800000u;
    case 5:
        return odd ? 0xB964F0u : 0xC35000u;
    case 6:
        return odd ? 0xE6A900u : 0xF30000u;
    default:
        return odd ? 0xF30000u : 0x800000u;
    }
}

static bool conditions_for_conversion(const halter_ads1293_sim_t *s)
{
    return (s->reg[ADS1293_OSC_CN] & ADS1293_OSC_STRTCLK) &&
           (s->reg[ADS1293_CONFIG] & 0x07u) == ADS1293_CONFIG_START_CON &&
           (s->reg[ADS1293_AFE_SHDN_CN] & 0x09u) == 0u &&
           s->reg[ADS1293_FLEX_CH1_CN] != 0u &&
           s->reg[ADS1293_DRDYB_SRC] == ADS1293_DRDYB_SRC_CH1_ECG;
}

/* Deterministic test signal (microvolts): 1 mV, 1.2 Hz sine plus a 1.5 mV, 40 ms
 * triangular spike every 0.8 s. A data-path test pattern, not a clinical waveform. */
static double signal_uv(double t)
{
    double v = 1000.0 * sin(2.0 * 3.14159265358979 * 1.2 * t);
    double ph = fmod(t, 0.8);
    if (ph < 0.04) {
        v += 1500.0 * (1.0 - fabs(ph - 0.02) / 0.02);
    }
    return v;
}

static uint32_t code_for(const halter_ads1293_sim_t *s, uint32_t n)
{
    uint8_t tst = (uint8_t)(s->reg[ADS1293_FLEX_CH1_CN] >> 6);
    if (tst != 0u) {
        return halter_ads1293_test_code(tst, adcmax(s)); /* built-in DC test signal */
    }
    double t = (double)n * (double)decimation(s) / (double)fs_hz(s);
    double vdiff = signal_uv(t) * 1e-6;
    double frac = 3.5 * vdiff / (2.0 * VREF_V) + 0.5;
    return (uint32_t)llround(frac * (double)adcmax(s));
}

uint32_t halter_ads1293_sim_code_for(const halter_ads1293_sim_t *sim, uint32_t n)
{
    return code_for(sim, n);
}

static void update_errors(halter_ads1293_sim_t *s)
{
    if (!(s->reg[ADS1293_OSC_CN] & ADS1293_OSC_STRTCLK)) {
        return; /* error registers need the digital clock */
    }
    s->reg[ADS1293_ERROR_LOD] |= (uint8_t)(s->lead_off & 0x3Fu);
    uint8_t cond = (uint8_t)((s->lead_off ? ADS1293_ERR_LEADOFF : 0u) |
                             (s->out_of_range ? ADS1293_ERR_CH1 : 0u));
    /* ERROR_STATUS only latches new conditions. */
    s->reg[ADS1293_ERROR_STATUS] |= (uint8_t)(cond & ~s->prev_status_cond);
    s->prev_status_cond = cond;
}

static void convert(halter_ads1293_sim_t *s)
{
    update_errors(s);
    if (s->masked_left > 0u) {
        s->masked_left--;
        return;
    }
    uint32_t code = s->force ? s->forced_code : code_for(s, s->conv_index);
    s->conv_index++;
    if (s->pending) {
        s->overruns++;
    }
    s->latched_code = code;
    s->pending = true;
    s->drdy_count++;
    s->reg[ADS1293_DATA_STATUS] |= ADS1293_DATA_STATUS_E1_DRDY;
    s->reg[ADS1293_DATA_CH1_ECG] = (uint8_t)(code >> 16);
    s->reg[ADS1293_DATA_CH1_ECG + 1u] = (uint8_t)(code >> 8);
    s->reg[ADS1293_DATA_CH1_ECG + 2u] = (uint8_t)code;
}

static void start_or_stop(halter_ads1293_sim_t *s)
{
    bool run = conditions_for_conversion(s);
    if (run && !s->running) {
        uint64_t now_tick = s->now_ns * fs_hz(s) / 1000000000ull;
        s->next_tick = now_tick + decimation(s);
        s->masked_left = ADS1293_STARTUP_MASK_PERIODS;
    }
    s->running = run;
}

void halter_ads1293_sim_advance_ns(halter_ads1293_sim_t *s, uint64_t ns)
{
    uint64_t end = s->now_ns + ns;
    while (s->running) {
        /* Time of the next conversion, rounded up to whole ns. */
        uint64_t t = (s->next_tick * 1000000000ull + fs_hz(s) - 1u) / fs_hz(s);
        if (t > end) {
            break;
        }
        s->now_ns = t;
        convert(s);
        s->next_tick += decimation(s);
    }
    s->now_ns = end;
}

static uint8_t read_reg(halter_ads1293_sim_t *s, uint8_t a)
{
    uint8_t v = s->reg[a];
    if (a == ADS1293_DATA_CH1_ECG + 2u) {
        /* Reading the last byte of the sample completes the read: DRDYB returns high. */
        s->pending = false;
        s->reg[ADS1293_DATA_STATUS] &= (uint8_t)~ADS1293_DATA_STATUS_E1_DRDY;
    } else if (a >= ADS1293_ERROR_LOD && a <= ADS1293_ERROR_SYNC) {
        s->reg[a] = 0; /* latched errors clear on read */
    }
    return v;
}

static void write_reg(halter_ads1293_sim_t *s, uint8_t a, uint8_t v)
{
    if (read_only(a) || a >= NREG) {
        return;
    }
    if (locked_while_converting(a) && (s->reg[ADS1293_CONFIG] & ADS1293_CONFIG_START_CON)) {
        return;
    }
    if ((a == ADS1293_R2_RATE || (a >= 0x22u && a <= 0x24u)) && !one_bit(v)) {
        v = a == ADS1293_R2_RATE ? 0x08u : 0x80u; /* "sets to default" rule */
    }
    s->reg[a] = v;
    start_or_stop(s);
}

static halter_status_t sim_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    halter_ads1293_sim_t *s = ctx;
    if (tx == NULL || rx == NULL || len < 2u) {
        return HALTER_ERR_ARG;
    }
    memset(rx, 0, len);
    if (s->no_response) {
        return HALTER_OK; /* the MCU cannot tell: data simply reads as zero */
    }
    uint8_t a = (uint8_t)(tx[0] & 0x7Fu);
    bool rd = (tx[0] & ADS1293_READ) != 0u;
    for (size_t i = 1; i < len; i++) {
        if (rd) {
            rx[i] = read_reg(s, a);
        } else {
            write_reg(s, a, tx[i]);
        }
        if (a < ADS1293_LAST_AUTOINC) {
            a++;
        }
    }
    return HALTER_OK;
}

halter_ads1293_sim_t *halter_ads1293_sim_create(void)
{
    halter_ads1293_sim_t *s = calloc(1, sizeof(*s));
    if (s == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < sizeof(k_defaults) / sizeof(k_defaults[0]); i++) {
        s->reg[k_defaults[i].addr] = k_defaults[i].val;
    }
    return s;
}

void halter_ads1293_sim_destroy(halter_ads1293_sim_t *sim)
{
    free(sim);
}

halter_afe_bus_t halter_ads1293_sim_bus(halter_ads1293_sim_t *sim)
{
    halter_afe_bus_t b = {.xfer = sim_xfer, .ctx = sim};
    return b;
}

uint32_t halter_ads1293_sim_drdy_count(const halter_ads1293_sim_t *sim)
{
    return sim->drdy_count;
}

bool halter_ads1293_sim_data_pending(const halter_ads1293_sim_t *sim)
{
    return sim->pending;
}

uint32_t halter_ads1293_sim_overruns(const halter_ads1293_sim_t *sim)
{
    return sim->overruns;
}

void halter_ads1293_sim_set_lead_off(halter_ads1293_sim_t *sim, uint8_t inputs_mask)
{
    sim->lead_off = inputs_mask;
}

void halter_ads1293_sim_set_out_of_range(halter_ads1293_sim_t *sim, bool on)
{
    sim->out_of_range = on;
}

void halter_ads1293_sim_force_code(halter_ads1293_sim_t *sim, bool on, uint32_t code)
{
    sim->force = on;
    sim->forced_code = code;
}

void halter_ads1293_sim_set_no_response(halter_ads1293_sim_t *sim, bool on)
{
    sim->no_response = on;
}

uint8_t halter_ads1293_sim_peek(const halter_ads1293_sim_t *sim, uint8_t addr)
{
    return addr < NREG ? sim->reg[addr] : 0u;
}

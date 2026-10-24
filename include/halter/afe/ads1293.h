/*
 * TI ADS1293 ECG front end: portable driver logic (register map, rate selection,
 * one-lead configuration, sample decode, error decode).
 * Source: TI SNAS602C (Dec 2014). Used on target (Zephyr SPI) and on host
 * against the register-level simulator.
 *
 * SPI frame: command byte (bit 7 = 1 read, 0 write; bits 6..0 address) then
 * data bytes; address auto-increments while CS stays asserted (up to 0x4F).
 */
#ifndef HALTER_ADS1293_H
#define HALTER_ADS1293_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "halter/common/halter_status.h"

/* Register addresses (SNAS602C Table 9). */
#define ADS1293_CONFIG 0x00u
#define ADS1293_FLEX_CH1_CN 0x01u
#define ADS1293_FLEX_CH2_CN 0x02u
#define ADS1293_FLEX_CH3_CN 0x03u
#define ADS1293_LOD_CN 0x06u
#define ADS1293_LOD_EN 0x07u
#define ADS1293_CMDET_EN 0x0Au
#define ADS1293_RLD_CN 0x0Cu
#define ADS1293_REF_CN 0x11u
#define ADS1293_OSC_CN 0x12u
#define ADS1293_AFE_RES 0x13u
#define ADS1293_AFE_SHDN_CN 0x14u
#define ADS1293_ERROR_LOD 0x18u
#define ADS1293_ERROR_STATUS 0x19u
#define ADS1293_ERROR_RANGE1 0x1Au
#define ADS1293_ERROR_SYNC 0x1Du
#define ADS1293_R2_RATE 0x21u
#define ADS1293_R3_RATE_CH1 0x22u
#define ADS1293_R1_RATE 0x25u
#define ADS1293_DRDYB_SRC 0x27u
#define ADS1293_MASK_DRDYB 0x29u
#define ADS1293_CH_CNFG 0x2Fu
#define ADS1293_DATA_STATUS 0x30u
#define ADS1293_DATA_CH1_ECG 0x37u /* 3 bytes, MSB first: verify on hardware */
#define ADS1293_REVID 0x40u
#define ADS1293_LAST_AUTOINC 0x4Fu

#define ADS1293_READ 0x80u
#define ADS1293_REVID_EXPECTED 0x01u

/* Register bits used by the driver. */
#define ADS1293_CONFIG_START_CON 0x01u
#define ADS1293_CONFIG_STANDBY 0x02u
#define ADS1293_OSC_STRTCLK 0x04u
#define ADS1293_AFE_RES_FS_HIGH_CH1 0x08u
#define ADS1293_SHDN_CH2_CH3 0x36u /* SDM and INA of channels 2 and 3 */
#define ADS1293_DRDYB_SRC_CH1_ECG 0x08u
#define ADS1293_CH_CNFG_E1_EN 0x10u
#define ADS1293_DATA_STATUS_E1_DRDY 0x20u

/* ERROR_STATUS bits. */
#define ADS1293_ERR_SYNCEDGE 0x80u
#define ADS1293_ERR_CH1 0x10u
#define ADS1293_ERR_LEADOFF 0x08u
#define ADS1293_ERR_BATLOW 0x04u
#define ADS1293_ERR_RLDRAIL 0x02u
#define ADS1293_ERR_CMOR 0x01u

#define ADS1293_FS_LOW_HZ 102400u
#define ADS1293_STARTUP_MASK_PERIODS 6u /* DRDYB masked for 6 ECG periods after start */

/* Bus: one CS-framed transfer of len bytes (tx and rx may alias neither). */
typedef struct {
    halter_status_t (*xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len);
    void *ctx;
} halter_afe_bus_t;

/* Decimation choice for channel 1 ECG. Only SNAS602C Table 8 settings
 * (fS = 102.4 kHz, R1 = 4) are supported, because ADCMAX is taken from that table. */
typedef struct {
    uint8_t r2;          /* 4, 5, 6 or 8 */
    uint8_t r3;          /* 4, 6, 8, 12, 16, 32, 64 or 128 */
    uint32_t period_ns;  /* exact output period */
    uint32_t adcmax;     /* full-scale code for this setting */
} halter_ads1293_rate_t;

/*
 * Pick the setting whose output rate is exactly rate_num / rate_den Hz.
 * HALTER_ERR_UNSUPPORTED if the ADS1293 cannot produce it exactly (e.g. 250 Hz).
 */
halter_status_t halter_ads1293_select_rate(uint32_t rate_num, uint32_t rate_den,
                                           halter_ads1293_rate_t *out);

/* Built-in test signal on channel 1 instead of the inputs (FLEX_CH1_CN TST1). */
#define HALTER_ADS1293_TEST_NONE 0u
#define HALTER_ADS1293_TEST_POSITIVE 1u /* +VREF/12 */
#define HALTER_ADS1293_TEST_NEGATIVE 2u /* -VREF/12 */
#define HALTER_ADS1293_TEST_ZERO 3u     /* inputs shorted */

/* One-lead configuration. Inputs are ADS1293 pins IN1..IN6 (1..6); rld_in 0 = none. */
typedef struct {
    uint8_t pos_in;
    uint8_t neg_in;
    uint8_t rld_in;
    uint8_t test_signal; /* HALTER_ADS1293_TEST_*; NONE for real inputs */
    halter_ads1293_rate_t rate;
} halter_ads1293_config_t;

/* Expected channel 1 code for a test signal (SNAS602C eq. 2/3, VTEST = VREF/12). */
uint32_t halter_ads1293_test_code(uint8_t test_signal, uint32_t adcmax);

/* Default routing pending the module schematic: IN1+, IN2-, RLD on IN3, 266.67 SPS. */
halter_status_t halter_ads1293_default_config(halter_ads1293_config_t *cfg);

halter_status_t halter_ads1293_read_reg(const halter_afe_bus_t *bus, uint8_t addr, uint8_t *val);
halter_status_t halter_ads1293_write_reg(const halter_afe_bus_t *bus, uint8_t addr, uint8_t val);

/* Check REVID. HALTER_ERR_FORMAT if the device does not answer as an ADS1293. */
halter_status_t halter_ads1293_identify(const halter_afe_bus_t *bus);

/*
 * Write the one-lead configuration, read every register back, then start
 * conversions (CONFIG = START_CON, standby off). Nothing is started if any
 * read-back differs.
 */
halter_status_t halter_ads1293_configure_and_start(const halter_afe_bus_t *bus,
                                                   const halter_ads1293_config_t *cfg);

/* Stop conversions and return to standby (unlocks configuration registers). */
halter_status_t halter_ads1293_stop(const halter_afe_bus_t *bus);

/* Read the channel 1 ECG code (24-bit unsigned). */
halter_status_t halter_ads1293_read_ch1(const halter_afe_bus_t *bus, uint32_t *code);

/*
 * Map an ADS1293 code to stored RAW24 (code - adcmax/2): lossless offset.
 * HALTER_ERR_FORMAT if code > adcmax (never clipped or altered).
 */
halter_status_t halter_ads1293_code_to_raw24(uint32_t code, uint32_t adcmax, int32_t *raw);

/* Decoded error state (reading ERROR_* registers clears latched bits). */
typedef struct {
    uint8_t lod_inputs; /* bit n = IN(n+1) lead off */
    uint8_t status;     /* ERROR_STATUS bits */
} halter_ads1293_errors_t;

halter_status_t halter_ads1293_read_errors(const halter_afe_bus_t *bus,
                                           halter_ads1293_errors_t *err);

#endif /* HALTER_ADS1293_H */

#include "spi_nand.h"

#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "halter/flash/onfi.h"

LOG_MODULE_REGISTER(spi_nand, LOG_LEVEL_INF);

/* Alliance AS5F datasheet Rev 3.2, Table 3-1. */
#define CMD_WRITE_ENABLE 0x06u
#define CMD_GET_FEATURE 0x0Fu
#define CMD_SET_FEATURE 0x1Fu
#define CMD_PAGE_READ 0x13u
#define CMD_READ_CACHE 0x03u
#define CMD_PROGRAM_LOAD 0x02u
#define CMD_PROGRAM_EXECUTE 0x10u
#define CMD_BLOCK_ERASE 0xD8u
#define CMD_READ_ID 0x9Fu
#define CMD_RESET 0xFFu

#define REG_LOCK 0xA0u
#define REG_CONFIG 0xB0u
#define REG_STATUS 0xC0u

#define LOCK_DEFAULT 0x38u
#define CFG_OTP_EN 0x40u
#define CFG_ECC_EN 0x10u

#define ST_OIP 0x01u
#define ST_WEL 0x02u
#define ST_E_FAIL 0x04u
#define ST_P_FAIL 0x08u
#define ST_ECC_MASK 0x30u
#define ST_ECC_SHIFT 4

#define MID_ALLIANCE 0x52u
#define DID_AS5F38G04SND 0x2Du

/* Busy limits: datasheet maximum plus margin. Exceeding them is "uncertain", never "cancelled". */
#define READ_TIMEOUT_US 2000u     /* tRD 140 us typ */
#define PROGRAM_TIMEOUT_US 5000u  /* tPROG 700 us max */
#define ERASE_TIMEOUT_US 20000u   /* tBERS 3 ms max */
#define RESET_TIMEOUT_US 10000u

static const struct spi_dt_spec bus =
    SPI_DT_SPEC_GET(DT_NODELABEL(nand0), SPI_WORD_SET(8) | SPI_TRANSFER_MSB, 0);

static halter_nand_geometry_t g_geo;
static halter_spi_nand_timing_t g_timing;
static uint8_t g_param[HALTER_ONFI_COPY_SIZE * HALTER_ONFI_COPIES];

static int xfer(const uint8_t *tx, size_t tx_len, uint8_t *rx, size_t rx_len)
{
    const struct spi_buf txb = {.buf = (void *)tx, .len = tx_len};
    const struct spi_buf_set txs = {.buffers = &txb, .count = 1};
    struct spi_buf rxb[2] = {{.buf = NULL, .len = tx_len}, {.buf = rx, .len = rx_len}};
    const struct spi_buf_set rxs = {.buffers = rxb, .count = 2};
    return spi_transceive_dt(&bus, &txs, rx_len != 0u ? &rxs : NULL);
}

/* Command header followed by a data block, in one chip-select assertion. */
static int write_with_data(const uint8_t *hdr, size_t hdr_len, const uint8_t *data, size_t len)
{
    const struct spi_buf txb[2] = {{.buf = (void *)hdr, .len = hdr_len},
                                   {.buf = (void *)data, .len = len}};
    const struct spi_buf_set txs = {.buffers = txb, .count = 2};
    return spi_write_dt(&bus, &txs);
}

static int get_feature(uint8_t reg, uint8_t *val)
{
    const uint8_t tx[2] = {CMD_GET_FEATURE, reg};
    return xfer(tx, sizeof(tx), val, 1);
}

static int set_feature(uint8_t reg, uint8_t val)
{
    const uint8_t tx[3] = {CMD_SET_FEATURE, reg, val};
    return xfer(tx, sizeof(tx), NULL, 0);
}

static int command(uint8_t cmd)
{
    return xfer(&cmd, 1, NULL, 0);
}

static int row_command(uint8_t cmd, uint32_t row)
{
    const uint8_t tx[4] = {cmd, (uint8_t)(row >> 16), (uint8_t)(row >> 8), (uint8_t)row};
    return xfer(tx, sizeof(tx), NULL, 0);
}

/* Poll until OIP clears. 0: ready (status in *st); -ETIMEDOUT: still busy. */
static int wait_ready(uint32_t timeout_us, uint8_t *st, uint32_t *elapsed_us)
{
    uint32_t start = k_cycle_get_32();
    for (;;) {
        int rc = get_feature(REG_STATUS, st);
        uint32_t us = (uint32_t)k_cyc_to_us_floor64(k_cycle_get_32() - start);
        if (rc != 0) {
            return rc;
        }
        if ((*st & ST_OIP) == 0u) {
            if (elapsed_us != NULL) {
                *elapsed_us = us;
            }
            return 0;
        }
        if (us > timeout_us) {
            return -ETIMEDOUT;
        }
        k_busy_wait(10);
    }
}

static void note_max(uint32_t *max, uint32_t us)
{
    if (us > *max) {
        *max = us;
    }
}

static halter_status_t read_page(void *ctx, uint32_t page, uint8_t *buf, halter_nand_ecc_t *ecc)
{
    (void)ctx;
    uint8_t st = 0;
    uint32_t us = 0;
    if (buf == NULL || ecc == NULL || page >= g_geo.block_count * g_geo.pages_per_block) {
        return HALTER_ERR_ARG;
    }
    if (row_command(CMD_PAGE_READ, page) != 0) {
        return HALTER_ERR_IO;
    }
    int rc = wait_ready(READ_TIMEOUT_US, &st, &us);
    if (rc == -ETIMEDOUT) {
        return HALTER_ERR_UNCERTAIN;
    }
    if (rc != 0) {
        return HALTER_ERR_IO;
    }
    note_max(&g_timing.read_max_us, us);
    switch ((st & ST_ECC_MASK) >> ST_ECC_SHIFT) {
    case 0:
        *ecc = HALTER_NAND_ECC_OK;
        break;
    case 2:
        *ecc = HALTER_NAND_ECC_UNCORRECTABLE;
        break;
    default: /* 1: corrected, 3: corrected at the ECC limit */
        *ecc = HALTER_NAND_ECC_CORRECTED;
        break;
    }
    const uint8_t tx[4] = {CMD_READ_CACHE, 0x00, 0x00, 0x00}; /* column 0, wrap 0, dummy */
    return xfer(tx, sizeof(tx), buf, g_geo.page_size) == 0 ? HALTER_OK : HALTER_ERR_IO;
}

static halter_status_t program_page(void *ctx, uint32_t page, const uint8_t *data)
{
    (void)ctx;
    uint8_t st = 0;
    uint32_t us = 0;
    if (data == NULL || page >= g_geo.block_count * g_geo.pages_per_block) {
        return HALTER_ERR_ARG;
    }
    /* Program Load (02h) at column 0 fills the main area; unloaded spare bytes stay 0xFF. */
    const uint8_t load[3] = {CMD_PROGRAM_LOAD, 0x00, 0x00};
    if (command(CMD_WRITE_ENABLE) != 0 ||
        write_with_data(load, sizeof(load), data, g_geo.page_size) != 0 ||
        row_command(CMD_PROGRAM_EXECUTE, page) != 0) {
        return HALTER_ERR_UNCERTAIN; /* bus error mid-sequence: outcome unknown */
    }
    int rc = wait_ready(PROGRAM_TIMEOUT_US, &st, &us);
    if (rc != 0) {
        return HALTER_ERR_UNCERTAIN;
    }
    note_max(&g_timing.program_max_us, us);
    return (st & ST_P_FAIL) != 0u ? HALTER_ERR_IO : HALTER_OK;
}

static halter_status_t erase_block(void *ctx, uint32_t block)
{
    (void)ctx;
    uint8_t st = 0;
    uint32_t us = 0;
    if (block >= g_geo.block_count) {
        return HALTER_ERR_ARG;
    }
    if (command(CMD_WRITE_ENABLE) != 0 ||
        row_command(CMD_BLOCK_ERASE, block * g_geo.pages_per_block) != 0) {
        return HALTER_ERR_UNCERTAIN;
    }
    int rc = wait_ready(ERASE_TIMEOUT_US, &st, &us);
    if (rc != 0) {
        return HALTER_ERR_UNCERTAIN;
    }
    note_max(&g_timing.erase_max_us, us);
    return (st & ST_E_FAIL) != 0u ? HALTER_ERR_IO : HALTER_OK;
}

static halter_status_t is_factory_bad(void *ctx, uint32_t block, bool *bad)
{
    (void)ctx;
    uint8_t st = 0;
    uint8_t mark = 0;
    if (bad == NULL || block >= g_geo.block_count) {
        return HALTER_ERR_ARG;
    }
    /* First spare byte of page 0 (datasheet section 14): non-0xFF means bad. */
    const uint16_t col = (uint16_t)g_geo.page_size;
    const uint8_t tx[4] = {CMD_READ_CACHE, (uint8_t)(col >> 8), (uint8_t)col, 0x00};
    if (row_command(CMD_PAGE_READ, block * g_geo.pages_per_block) != 0 ||
        wait_ready(READ_TIMEOUT_US, &st, NULL) != 0 || xfer(tx, sizeof(tx), &mark, 1) != 0) {
        return HALTER_ERR_IO;
    }
    *bad = mark != 0xFFu;
    return HALTER_OK;
}

static const halter_nand_ops_t k_ops = {
    .read_page = read_page,
    .program_page = program_page,
    .erase_block = erase_block,
    .is_factory_bad = is_factory_bad,
};

static int read_onfi(halter_onfi_info_t *info)
{
    uint8_t cfg = 0, st = 0;
    int rc = get_feature(REG_CONFIG, &cfg);
    if (rc == 0) {
        rc = set_feature(REG_CONFIG, (uint8_t)(cfg | CFG_OTP_EN));
    }
    if (rc == 0) {
        rc = row_command(CMD_PAGE_READ, 0);
    }
    if (rc == 0) {
        rc = wait_ready(READ_TIMEOUT_US, &st, NULL);
    }
    if (rc == 0) {
        const uint8_t tx[4] = {CMD_READ_CACHE, 0x00, 0x00, 0x00};
        rc = xfer(tx, sizeof(tx), g_param, sizeof(g_param));
    }
    (void)set_feature(REG_CONFIG, (uint8_t)(cfg & ~CFG_OTP_EN));
    if (rc != 0) {
        return rc;
    }
    return halter_onfi_parse(g_param, sizeof(g_param), info) == HALTER_OK ? 0 : -EBADMSG;
}

int halter_spi_nand_init(halter_nand_t *dev)
{
    uint8_t st = 0, id[2] = {0}, did = 0, cfg = 0, lock = 0;
    if (dev == NULL || !spi_is_ready_dt(&bus)) {
        return -ENODEV;
    }
    k_msleep(5); /* tPUW */
    if (command(CMD_RESET) != 0 || wait_ready(RESET_TIMEOUT_US, &st, NULL) != 0) {
        return -EIO;
    }
    const uint8_t id0[2] = {CMD_READ_ID, 0x00};
    const uint8_t id1[2] = {CMD_READ_ID, 0x01};
    if (xfer(id0, sizeof(id0), id, sizeof(id)) != 0 || xfer(id1, sizeof(id1), &did, 1) != 0) {
        return -EIO;
    }
    if (id[0] != MID_ALLIANCE || did != DID_AS5F38G04SND) {
        LOG_ERR("unexpected NAND ID %02x/%02x", id[0], did);
        return -ENODEV;
    }
    halter_onfi_info_t info;
    const halter_nand_geometry_t want = HALTER_NAND_GEOMETRY_AS5F38G04SND;
    if (read_onfi(&info) != 0 || halter_onfi_geometry(&info, &g_geo) != HALTER_OK ||
        memcmp(&g_geo, &want, sizeof(g_geo)) != 0) {
        LOG_ERR("ONFI geometry check failed");
        return -ENODEV;
    }
    /* Internal ECC must be on; OTP access off. */
    if (get_feature(REG_CONFIG, &cfg) != 0 || (cfg & (CFG_ECC_EN | CFG_OTP_EN)) != CFG_ECC_EN) {
        LOG_ERR("unexpected config register 0x%02x", cfg);
        return -EIO;
    }
    /* Clear block lock (BP2..BP0) so program/erase are accepted. */
    if (set_feature(REG_LOCK, 0x00) != 0 || get_feature(REG_LOCK, &lock) != 0 || lock != 0x00u) {
        LOG_ERR("block unlock failed (A0=0x%02x)", lock);
        return -EIO;
    }
    memset(&g_timing, 0, sizeof(g_timing));
    dev->ops = &k_ops;
    dev->ctx = NULL;
    dev->geometry = g_geo;
    return 0;
}

int halter_spi_nand_lock(void)
{
    uint8_t lock = 0;
    if (set_feature(REG_LOCK, LOCK_DEFAULT) != 0 || get_feature(REG_LOCK, &lock) != 0) {
        return -EIO;
    }
    return lock == LOCK_DEFAULT ? 0 : -EIO;
}

halter_spi_nand_timing_t halter_spi_nand_timing(void)
{
    return g_timing;
}

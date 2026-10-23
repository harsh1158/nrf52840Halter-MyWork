/*
 * Read-only SPI NAND bring-up probe (WBS 4.1 step 1).
 *
 * Commands used (Alliance AS5F datasheet Rev 3.2): RESET FFh, READ ID 9Fh,
 * GET FEATURE 0Fh, SET FEATURE 1Fh (only B0h OTP_EN, restored afterwards),
 * PAGE READ 13h, READ FROM CACHE 03h. No WRITE ENABLE, PROGRAM or ERASE
 * command exists in this file. Block lock (A0h) is left at its power-on
 * default (locked), so the device itself rejects program/erase.
 */
#include "nand_probe.h"

#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "halter/flash/nand_geometry.h"
#include "halter/flash/onfi.h"

LOG_MODULE_REGISTER(nand_probe, LOG_LEVEL_INF);

#define CMD_RESET 0xFFu
#define CMD_READ_ID 0x9Fu
#define CMD_GET_FEATURE 0x0Fu
#define CMD_SET_FEATURE 0x1Fu
#define CMD_PAGE_READ 0x13u
#define CMD_READ_CACHE 0x03u

#define REG_LOCK 0xA0u
#define REG_CONFIG 0xB0u
#define REG_STATUS 0xC0u

#define CFG_OTP_EN 0x40u
#define ST_OIP 0x01u
#define ST_ECC_MASK 0x30u
#define ST_ECC_SHIFT 4

#define EXPECT_MID 0x52u /* Alliance Memory */
#define EXPECT_DID 0x2Du /* AS5F38G04SND-08LIN */

#define SPARE_BYTE0_COLUMN 4096u /* first spare byte: factory bad-block mark */
#define BAD_LIST_MAX 100u

static const struct spi_dt_spec nand =
    SPI_DT_SPEC_GET(DT_NODELABEL(nand0), SPI_WORD_SET(8) | SPI_TRANSFER_MSB, 0);

static uint8_t g_param[1024];
static uint8_t g_page[4096];

/* Send tx, then clock in rx_len bytes into rx (rx may be NULL when rx_len is 0). */
static int xfer(const uint8_t *tx, size_t tx_len, uint8_t *rx, size_t rx_len)
{
    const struct spi_buf txb = {.buf = (void *)tx, .len = tx_len};
    const struct spi_buf_set txs = {.buffers = &txb, .count = 1};
    struct spi_buf rxb[2] = {{.buf = NULL, .len = tx_len}, {.buf = rx, .len = rx_len}};
    const struct spi_buf_set rxs = {.buffers = rxb, .count = rx_len ? 2u : 1u};
    return spi_transceive_dt(&nand, &txs, rx_len ? &rxs : NULL);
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

/* Poll OIP until ready. Returns the final status, or -ETIMEDOUT. */
static int wait_ready(uint32_t timeout_us, uint8_t *status)
{
    for (uint32_t t = 0; t <= timeout_us; t += 10u) {
        int rc = get_feature(REG_STATUS, status);
        if (rc != 0) {
            return rc;
        }
        if ((*status & ST_OIP) == 0u) {
            return 0;
        }
        k_busy_wait(10);
    }
    return -ETIMEDOUT;
}

static int page_read(uint32_t row, uint8_t *status)
{
    const uint8_t tx[4] = {CMD_PAGE_READ, (uint8_t)(row >> 16), (uint8_t)(row >> 8), (uint8_t)row};
    int rc = xfer(tx, sizeof(tx), NULL, 0);
    return rc != 0 ? rc : wait_ready(2000, status);
}

static int read_cache(uint16_t column, uint8_t *buf, size_t len)
{
    const uint8_t tx[4] = {CMD_READ_CACHE, (uint8_t)(column >> 8), (uint8_t)column, 0x00};
    return xfer(tx, sizeof(tx), buf, len);
}

static uint32_t cycles_to_us(uint32_t cycles)
{
    return (uint32_t)k_cyc_to_us_floor64(cycles);
}

static int read_parameter_page(halter_onfi_info_t *info)
{
    uint8_t cfg = 0, st = 0, restored = 0;
    int rc = get_feature(REG_CONFIG, &cfg);
    if (rc == 0) {
        rc = set_feature(REG_CONFIG, (uint8_t)(cfg | CFG_OTP_EN));
    }
    if (rc == 0) {
        rc = page_read(0x000000u, &st); /* OTP page 00h: parameter page */
    }
    if (rc == 0) {
        rc = read_cache(0, g_param, sizeof(g_param));
    }
    /* Always restore normal array access. */
    (void)set_feature(REG_CONFIG, cfg);
    (void)get_feature(REG_CONFIG, &restored);
    if (restored != cfg) {
        LOG_ERR("B0 not restored: 0x%02x (was 0x%02x)", restored, cfg);
        return -EIO;
    }
    if (rc != 0) {
        LOG_ERR("parameter page read failed: %d", rc);
        return rc;
    }
    halter_status_t s = halter_onfi_parse(g_param, sizeof(g_param), info);
    LOG_INF("param page: signature %c%c%c%c, CRC %s (copy %u)", g_param[0], g_param[1],
            g_param[2], g_param[3], s == HALTER_OK ? "PASS" : "FAIL",
            s == HALTER_OK ? info->copy_used : 0u);
    return s == HALTER_OK ? 0 : -EBADMSG;
}

int halter_nand_probe(void)
{
    int problems = 0;
    if (!spi_is_ready_dt(&nand)) {
        LOG_ERR("SPI bus not ready");
        return -ENODEV;
    }
    k_msleep(5); /* tPUW max 4 ms */

    uint8_t st = 0;
    const uint8_t reset = CMD_RESET;
    if (xfer(&reset, 1, NULL, 0) != 0 || wait_ready(10000, &st) != 0) {
        LOG_ERR("reset: no ready status (st 0x%02x): check wiring/power", st);
        return -EIO;
    }

    uint8_t a0 = 0, b0 = 0, c0 = 0;
    (void)get_feature(REG_LOCK, &a0);
    (void)get_feature(REG_CONFIG, &b0);
    (void)get_feature(REG_STATUS, &c0);
    LOG_INF("features: A0=0x%02x (lock) B0=0x%02x (config) C0=0x%02x (status)", a0, b0, c0);

    uint8_t id[2] = {0}, did1 = 0;
    const uint8_t id0_cmd[2] = {CMD_READ_ID, 0x00};
    const uint8_t id1_cmd[2] = {CMD_READ_ID, 0x01};
    (void)xfer(id0_cmd, sizeof(id0_cmd), id, sizeof(id));
    (void)xfer(id1_cmd, sizeof(id1_cmd), &did1, 1);
    LOG_INF("READ ID: MID=0x%02x DID=0x%02x (addr 01h: 0x%02x); expect 0x%02x/0x%02x", id[0],
            id[1], did1, EXPECT_MID, EXPECT_DID);
    if ((id[0] == 0x00u && id[1] == 0x00u) || (id[0] == 0xFFu && id[1] == 0xFFu)) {
        LOG_ERR("ID reads all 0x%02x: no device response (wiring, CS or power)", id[0]);
        return -ENODEV;
    }
    if (id[0] != EXPECT_MID || did1 != EXPECT_DID) {
        LOG_WRN("ID does not match AS5F38G04SND-08LIN");
        problems++;
    }

    halter_onfi_info_t info;
    halter_nand_geometry_t g = {0};
    if (read_parameter_page(&info) == 0) {
        LOG_INF("ONFI: %s %s, JEDEC 0x%02x", info.manufacturer, info.model, info.jedec_id);
        LOG_INF("ONFI: page %u+%u B, %u pages/block, %u blocks, max bad %u, %u program/page",
                info.page_size, info.spare_size, info.pages_per_block, info.blocks_per_lun,
                info.max_bad_blocks_per_lun, info.programs_per_page);
        LOG_INF("ONFI: tPROG %u us, tBERS %u us, tR %u us, ECC %u bits", info.t_prog_max_us,
                info.t_bers_max_us, info.t_r_max_us, info.ecc_bits);
        const halter_nand_geometry_t want = HALTER_NAND_GEOMETRY_AS5F38G04SND;
        if (halter_onfi_geometry(&info, &g) != HALTER_OK ||
            memcmp(&g, &want, sizeof(g)) != 0) {
            LOG_WRN("geometry differs from datasheet constant");
            problems++;
        } else {
            LOG_INF("geometry matches HALTER_NAND_GEOMETRY_AS5F38G04SND");
        }
    } else {
        problems++;
        g = (halter_nand_geometry_t)HALTER_NAND_GEOMETRY_AS5F38G04SND;
    }

    /* Timing: one page read to cache and one full 4 KB cache transfer at 8 MHz. */
    uint32_t t0 = k_cycle_get_32();
    int rc = page_read(0, &st);
    uint32_t t1 = k_cycle_get_32();
    if (rc == 0) {
        rc = read_cache(0, g_page, sizeof(g_page));
    }
    uint32_t t2 = k_cycle_get_32();
    LOG_INF("block 0 page 0: tRD+poll %u us, 4096 B transfer %u us, ECC status %u, rc %d",
            cycles_to_us(t1 - t0), cycles_to_us(t2 - t1), (st & ST_ECC_MASK) >> ST_ECC_SHIFT,
            rc);

    /* Factory bad-block scan: first spare byte of page 0 of every block. */
    uint32_t bad = 0;
    uint16_t list[BAD_LIST_MAX];
    t0 = k_cycle_get_32();
    uint32_t nonblank = 0, first_nonblank = UINT32_MAX;
    for (uint32_t b = 0; b < g.block_count; b++) {
        uint8_t mark = 0;
        uint8_t head[16];
        if (page_read(b * g.pages_per_block, &st) != 0 ||
            read_cache(SPARE_BYTE0_COLUMN, &mark, 1) != 0 ||
            read_cache(0, head, sizeof(head)) != 0) {
            LOG_ERR("scan read failed at block %u", b);
            problems++;
            break;
        }
        bool blank = true;
        for (size_t i = 0; i < sizeof(head); i++) {
            blank = blank && head[i] == 0xFFu;
        }
        if (!blank && mark == 0xFFu) {
            nonblank++;
            first_nonblank = first_nonblank == UINT32_MAX ? b : first_nonblank;
        }
        if (mark != 0xFFu) {
            LOG_INF("  bad block %u: mark 0x%02x, ECC %u", b, mark,
                    (st & ST_ECC_MASK) >> ST_ECC_SHIFT);
            k_msleep(2);
            if (bad < BAD_LIST_MAX) {
                list[bad] = (uint16_t)b;
            }
            bad++;
        }
    }
    t1 = k_cycle_get_32();
    LOG_INF("factory bad blocks: %u of %u (limit %u), scan %u ms", bad, g.block_count,
            g.block_count - g.min_good_blocks, cycles_to_us(t1 - t0) / 1000u);
    LOG_INF("good blocks with data in page 0: %u (first %d)", nonblank,
            first_nonblank == UINT32_MAX ? -1 : (int)first_nonblank);
    (void)list;
    if (bad > g.block_count - g.min_good_blocks) {
        LOG_WRN("more bad blocks than the datasheet allows");
        problems++;
    }

    (void)get_feature(REG_LOCK, &a0);
    (void)get_feature(REG_CONFIG, &b0);
    LOG_INF("after probe: A0=0x%02x B0=0x%02x (unchanged expected)", a0, b0);
    LOG_INF("NAND probe: %s", problems == 0 ? "PASS" : "CHECK WARNINGS");
    return problems == 0 ? 0 : -EIO;
}

/*
 * HALTER firmware scaffold (WBS 3.1).
 *
 * Proves: build for the verified board target, UF2 flashing, USB console,
 * GPIO, and that the portable HALTER library runs on target. No ECG, NAND or
 * BLE behaviour yet.
 */
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>
#include <hal/nrf_power.h>

#include "halter/common/halter_version.h"
#include "halter/flash/page.h"
#include "halter/util/crc32.h"
#include "nand_probe.h"

LOG_MODULE_REGISTER(halter, LOG_LEVEL_INF);

static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

#define CONSOLE_WAIT_MS 5000

/* USB CDC console: give a host terminal up to CONSOLE_WAIT_MS to open the port so
 * the boot banner is not lost. Boot continues regardless. */
static void wait_for_console(void)
{
    const struct device *console = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
    if (!device_is_ready(console)) {
        return;
    }
    /* Bench builds wait for the host indefinitely so no result line is lost. */
    const bool forever = IS_ENABLED(CONFIG_HALTER_STORAGE_BENCH);
    for (int waited = 0; forever || waited < CONSOLE_WAIT_MS; waited += 50) {
        uint32_t dtr = 0;
        if (uart_line_ctrl_get(console, UART_LINE_CTRL_DTR, &dtr) == 0 && dtr != 0u) {
            k_msleep(100); /* let the host finish opening */
            return;
        }
        k_msleep(50);
    }
}

/* On-target check of the portable CRC-32 against the standard check value. */
static bool crc_self_test(void)
{
    static const uint8_t check[] = "123456789";
    return halter_crc32(check, 9) == 0xCBF43926u;
}

#ifdef CONFIG_HALTER_ENGINEERING_BUILD
/* Engineering convenience: a host opening the console at 1200 baud requests the
 * Adafruit UF2 bootloader (GPREGRET magic 0x57), as with Arduino-style boards. */
#define UF2_BOOTLOADER_MAGIC 0x57u

/* Own thread, so the request works whatever main is doing (including long bench runs). */
static void bootloader_request_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    const struct device *console = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
    for (;;) {
        uint32_t baud = 0;
        if (device_is_ready(console) &&
            uart_line_ctrl_get(console, UART_LINE_CTRL_BAUD_RATE, &baud) == 0 && baud == 1200u) {
            LOG_WRN("1200-baud touch: rebooting to UF2 bootloader");
            k_msleep(100);
            nrf_power_gpregret_set(NRF_POWER, 0, UF2_BOOTLOADER_MAGIC);
            sys_reboot(SYS_REBOOT_COLD);
        }
        k_msleep(100);
    }
}

K_THREAD_DEFINE(bootloader_request, 1024, bootloader_request_thread, NULL, NULL, NULL,
                K_LOWEST_APPLICATION_THREAD_PRIO, 0, 0);
#endif

int main(void)
{
    /* Reset cause (nRF52840 POWER.RESETREAS), then clear it for the next boot. */
    uint32_t resetreas = nrf_power_resetreas_get(NRF_POWER);
    nrf_power_resetreas_clear(NRF_POWER, resetreas);
    wait_for_console();
    LOG_INF("reset cause RESETREAS=0x%08x", resetreas);
    uint32_t v = halter_version();
    LOG_INF("HALTER fw %u.%u.%u (engineering build, no clinical use)", (unsigned)(v >> 16),
            (unsigned)((v >> 8) & 0xFFu), (unsigned)(v & 0xFFu));
    LOG_INF("page format v%u, header %u B, trailer %u B", HALTER_PAGE_VERSION,
            HALTER_PAGE_HEADER_SIZE, HALTER_PAGE_TRAILER_SIZE);
    LOG_INF("crc32 self-test: %s", crc_self_test() ? "PASS" : "FAIL");

#ifdef CONFIG_HALTER_NAND_PROBE
    (void)halter_nand_probe();
#endif
#ifdef CONFIG_HALTER_AFE_PROBE
    extern int halter_afe_probe(void);
    (void)halter_afe_probe();
#endif
#ifdef CONFIG_HALTER_BLE
    extern int halter_ble_start(void);
    extern int halter_app_start(void);
    /* App first: storage mounted and lifecycle restored before BLE advertises. */
    (void)halter_app_start();
    (void)halter_ble_start();
#endif
#ifdef CONFIG_HALTER_AFE_BENCH
    extern int halter_afe_bench(void);
    (void)halter_afe_bench();
#endif
#ifdef CONFIG_HALTER_NAND_BENCH
    extern int halter_nand_bench(void);
    (void)halter_nand_bench();
#endif
#ifdef CONFIG_HALTER_STORAGE_BENCH
    extern int halter_storage_bench(void);
    (void)halter_storage_bench();
#endif

    if (!gpio_is_ready_dt(&led) || gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE) != 0) {
        LOG_ERR("LED not available");
    }

    uint32_t tick = 0;
    for (;;) {
        if ((tick % 5u) == 0u) {
            (void)gpio_pin_toggle_dt(&led);
        }
        if ((tick % 50u) == 0u) {
            LOG_INF("alive, uptime %lld ms", k_uptime_get());
        }
        tick++;
        k_msleep(100);
    }
    return 0;
}

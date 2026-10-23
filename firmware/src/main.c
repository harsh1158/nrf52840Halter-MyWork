/*
 * HALTER firmware scaffold (WBS 3.1).
 *
 * Proves: build for the verified board target, UF2 flashing, USB console,
 * GPIO, and that the portable HALTER library runs on target. No ECG, NAND or
 * BLE behaviour yet.
 */
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>

#include "halter/common/halter_version.h"
#include "halter/flash/page.h"
#include "halter/util/crc32.h"

LOG_MODULE_REGISTER(halter, LOG_LEVEL_INF);

static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

/* On-target check of the portable CRC-32 against the standard check value. */
static bool crc_self_test(void)
{
    static const uint8_t check[] = "123456789";
    return halter_crc32(check, 9) == 0xCBF43926u;
}

int main(void)
{
    uint32_t v = halter_version();
    LOG_INF("HALTER fw %u.%u.%u (engineering build, no clinical use)", (unsigned)(v >> 16),
            (unsigned)((v >> 8) & 0xFFu), (unsigned)(v & 0xFFu));
    LOG_INF("page format v%u, header %u B, trailer %u B", HALTER_PAGE_VERSION,
            HALTER_PAGE_HEADER_SIZE, HALTER_PAGE_TRAILER_SIZE);
    LOG_INF("crc32 self-test: %s", crc_self_test() ? "PASS" : "FAIL");

    if (!gpio_is_ready_dt(&led) || gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE) != 0) {
        LOG_ERR("LED not available");
    }

    uint32_t beat = 0;
    for (;;) {
        (void)gpio_pin_toggle_dt(&led);
        if ((beat++ % 10u) == 0u) {
            LOG_INF("alive, uptime %lld ms", k_uptime_get());
        }
        k_msleep(500);
    }
    return 0;
}

/*
 * HALTER USB device (WBS 7.2): own device_next context with two functions,
 * the CDC ACM console and the HALTER export vendor interface (bulk IN/OUT,
 * Full Speed, 64-byte packets). Frames are a byte stream: OUT data goes to a
 * ring buffer, a protocol thread parses frames (src/usb/usb_proto.c), handles
 * them (src/usb/export_server.c) and sends one response frame each.
 *
 * Engineering VID/PID (Zephyr project 0x2fe3:0x0004); a product needs its own.
 * Windows driver binding (MS OS descriptors / WinUSB) is not done yet.
 */
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/usb/udc.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/toolchain.h>
#include <zephyr/usb/usbd.h>

#include "halter/usb/export_server.h"
#include "halter/usb/usb_proto.h"

LOG_MODULE_REGISTER(halter_usb, LOG_LEVEL_INF);

/* Provided by app.c; builds without the app (benches) export nothing. */
__weak halter_export_server_t *halter_app_export_server(void)
{
    return NULL;
}

/* ---- vendor class ---- */

struct halter_usb_desc {
    struct usb_if_descriptor if0;
    struct usb_ep_descriptor out_ep;
    struct usb_ep_descriptor in_ep;
    struct usb_desc_header nil;
};

static struct halter_usb_desc g_desc = {
    .if0 = {.bLength = sizeof(struct usb_if_descriptor), .bDescriptorType = USB_DESC_INTERFACE,
            .bInterfaceNumber = 0, .bAlternateSetting = 0, .bNumEndpoints = 2,
            .bInterfaceClass = USB_BCC_VENDOR, .bInterfaceSubClass = 0x48 /* 'H' */,
            .bInterfaceProtocol = 0x01, .iInterface = 0},
    .out_ep = {.bLength = sizeof(struct usb_ep_descriptor), .bDescriptorType = USB_DESC_ENDPOINT,
               .bEndpointAddress = 0x01, .bmAttributes = USB_EP_TYPE_BULK,
               .wMaxPacketSize = sys_cpu_to_le16(64U), .bInterval = 0},
    .in_ep = {.bLength = sizeof(struct usb_ep_descriptor), .bDescriptorType = USB_DESC_ENDPOINT,
              .bEndpointAddress = 0x81, .bmAttributes = USB_EP_TYPE_BULK,
              .wMaxPacketSize = sys_cpu_to_le16(64U), .bInterval = 0},
    .nil = {.bLength = 0, .bDescriptorType = 0},
};

static const struct usb_desc_header *g_fs_desc[] = {
    (struct usb_desc_header *)&g_desc.if0,
    (struct usb_desc_header *)&g_desc.in_ep,
    (struct usb_desc_header *)&g_desc.out_ep,
    (struct usb_desc_header *)&g_desc.nil,
};

static struct usbd_class_data *g_class;
static atomic_t g_enabled;
RING_BUF_DECLARE(g_rx_ring, 2048);
static K_SEM_DEFINE(g_rx_sem, 0, 1);
static K_SEM_DEFINE(g_tx_sem, 0, 1);

static int submit_out(struct usbd_class_data *c)
{
    struct net_buf *buf = usbd_ep_buf_alloc(c, g_desc.out_ep.bEndpointAddress, 64);
    if (buf == NULL) {
        return -ENOMEM;
    }
    int err = usbd_ep_enqueue(c, buf);
    if (err != 0) {
        usbd_ep_buf_free(usbd_class_get_ctx(c), buf);
    }
    return err;
}

static int cls_request(struct usbd_class_data *c, struct net_buf *buf, int err)
{
    struct udc_buf_info *bi = udc_get_buf_info(buf);
    if (bi->ep == g_desc.out_ep.bEndpointAddress) {
        if (err == 0 && buf->len > 0u) {
            if (ring_buf_put(&g_rx_ring, buf->data, buf->len) != buf->len) {
                LOG_WRN("rx ring full: %u bytes dropped", buf->len); /* host gets a CRC error */
            }
            k_sem_give(&g_rx_sem);
        }
        usbd_ep_buf_free(usbd_class_get_ctx(c), buf);
        if (atomic_get(&g_enabled) && err != -ECONNABORTED) {
            (void)submit_out(c);
        }
    } else {
        usbd_ep_buf_free(usbd_class_get_ctx(c), buf);
        k_sem_give(&g_tx_sem);
    }
    return 0;
}

static void *cls_get_desc(struct usbd_class_data *c, const enum usbd_speed speed)
{
    ARG_UNUSED(c);
    ARG_UNUSED(speed);
    return g_fs_desc;
}

static void cls_enable(struct usbd_class_data *c)
{
    g_class = c;
    if (!atomic_set(&g_enabled, 1)) {
        (void)submit_out(c);
        LOG_INF("export interface enabled");
    }
}

static void cls_disable(struct usbd_class_data *c)
{
    ARG_UNUSED(c);
    atomic_set(&g_enabled, 0);
    k_sem_give(&g_tx_sem); /* release a waiting sender */
}

static int cls_init(struct usbd_class_data *c)
{
    g_class = c;
    return 0;
}

static struct usbd_class_api g_api = {
    .request = cls_request,
    .get_desc = cls_get_desc,
    .enable = cls_enable,
    .disable = cls_disable,
    .init = cls_init,
};

USBD_DEFINE_CLASS(halter_export, &g_api, NULL, NULL);

/* ---- device context ---- */

USBD_DEVICE_DEFINE(halter_usbd, DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0)), 0x2fe3, 0x0004);
USBD_DESC_LANG_DEFINE(halter_lang);
USBD_DESC_MANUFACTURER_DEFINE(halter_mfr, "HALTER engineering");
USBD_DESC_PRODUCT_DEFINE(halter_product, "HALTER Holter (engineering)");
USBD_DESC_SERIAL_NUMBER_DEFINE(halter_sn);
USBD_DESC_CONFIG_DEFINE(halter_cfg_desc, "FS Configuration");
USBD_CONFIGURATION_DEFINE(halter_fs_config, 0, 100, &halter_cfg_desc);

static int halter_usb_init(void)
{
    int err = 0;
    const struct usbd_desc_node *descs[] = {&halter_lang, &halter_mfr, &halter_product, &halter_sn};
    for (size_t i = 0; i < ARRAY_SIZE(descs) && err == 0; i++) {
        err = usbd_add_descriptor(&halter_usbd, (struct usbd_desc_node *)descs[i]);
    }
    if (err == 0) {
        err = usbd_add_configuration(&halter_usbd, USBD_SPEED_FS, &halter_fs_config);
    }
    if (err == 0) {
        err = usbd_register_class(&halter_usbd, "cdc_acm_0", USBD_SPEED_FS, 1);
    }
    if (err == 0) {
        err = usbd_register_class(&halter_usbd, "halter_export", USBD_SPEED_FS, 1);
    }
    if (err == 0) {
        /* Composite with CDC ACM: class codes come from interface descriptors (IAD). */
        err = usbd_device_set_code_triple(&halter_usbd, USBD_SPEED_FS, USB_BCC_MISCELLANEOUS, 0x02, 0x01);
    }
    if (err == 0) {
        err = usbd_init(&halter_usbd);
    }
    if (err == 0) {
        err = usbd_enable(&halter_usbd);
    }
    return err;
}
SYS_INIT(halter_usb_init, APPLICATION, 0);

/* ---- protocol thread ---- */

static halter_usb_rx_t g_rx;
static uint8_t g_resp[HALTER_USB_MAX_FRAME];

static void send_frame(const uint8_t *data, size_t len)
{
    if (!atomic_get(&g_enabled) || g_class == NULL) {
        return;
    }
    struct net_buf *buf = usbd_ep_buf_alloc(g_class, g_desc.in_ep.bEndpointAddress, len);
    if (buf == NULL) {
        LOG_ERR("no IN buffer for %u bytes", (unsigned)len);
        return;
    }
    net_buf_add_mem(buf, data, len);
    if ((len % 64u) == 0u) {
        udc_ep_buf_set_zlp(buf); /* end of frame visible to the host */
    }
    k_sem_reset(&g_tx_sem);
    if (usbd_ep_enqueue(g_class, buf) != 0) {
        usbd_ep_buf_free(usbd_class_get_ctx(g_class), buf);
        return;
    }
    if (k_sem_take(&g_tx_sem, K_SECONDS(5)) != 0) {
        LOG_WRN("host did not read a %u-byte response", (unsigned)len);
    }
}

static void protocol_thread(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    uint8_t chunk[128];
    halter_usb_rx_init(&g_rx, HALTER_USB_MAX_CONTROL_PAYLOAD);
    for (;;) {
        k_sem_take(&g_rx_sem, K_FOREVER);
        uint32_t n;
        while ((n = ring_buf_get(&g_rx_ring, chunk, sizeof(chunk))) > 0u) {
            size_t pos = 0;
            while (pos < n) {
                size_t used = 0, out_len = 0;
                halter_usb_hdr_t h;
                const uint8_t *p = NULL;
                uint16_t err = 0;
                halter_status_t s = halter_usb_rx_feed(&g_rx, chunk + pos, n - pos, &used, &h, &p, &err);
                pos += used;
                halter_export_server_t *srv = halter_app_export_server();
                if ((s == HALTER_OK || s == HALTER_ERR_FORMAT) && srv != NULL) {
                    if (halter_export_handle(srv, s == HALTER_OK ? &h : NULL, p,
                                             s == HALTER_OK ? 0u : err, g_resp, sizeof(g_resp),
                                             &out_len) == HALTER_OK) {
                        send_frame(g_resp, out_len);
                    }
                } else if (s != HALTER_ERR_LENGTH) {
                    break;
                }
            }
        }
    }
}
K_THREAD_DEFINE(usb_proto_tid, 3072, protocol_thread, NULL, NULL, NULL, 7, 0, 0);

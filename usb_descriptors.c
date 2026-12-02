#include "tusb.h"

#define USB_VID 0xCafe
#define USB_PID 0x4011
#define USB_BCD 0x0200

enum { ITF_NUM_CDC = 0, ITF_NUM_CDC_DATA, ITF_NUM_TOTAL };
enum { EPNUM_CDC_NOTIF = 0x81, EPNUM_CDC_OUT = 0x02, EPNUM_CDC_IN = 0x82 };

uint8_t const desc_device[] = {
    0x12, TUSB_DESC_DEVICE, 0x00, 0x02,
    TUSB_CLASS_MISC, MISC_SUBCLASS_COMMON, MISC_PROTOCOL_IAD,
    0x40, USB_VID & 0xff, USB_VID >> 8,
    USB_PID & 0xff, USB_PID >> 8,
    USB_BCD & 0xff, USB_BCD >> 8,
    0x01, 0x02, 0x03, 0x01
};

uint8_t const *tud_descriptor_device_cb(void) {
    return desc_device;
}

uint8_t const desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0,
        TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN,
        TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC, 4,
        EPNUM_CDC_NOTIF, 8, EPNUM_CDC_OUT, EPNUM_CDC_IN, 64)
};

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return desc_configuration;
}

char const *string_desc_arr[] = {
    (const char[]){0x09, 0x04},
    "OpenAI",
    "Pico 2 W Unit CAM Programmer",
    "USB CDC UART Bridge",
    "CDC"
};

static uint16_t desc_string[32];

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    uint8_t count;

    if (index == 0) {
        desc_string[1] = 0x0409;
        count = 1;
    } else {
        if (index >= sizeof(string_desc_arr) / sizeof(string_desc_arr[0])) {
            return NULL;
        }
        const char *str = string_desc_arr[index];
        count = 0;
        while (str[count] && count < 31) {
            desc_string[1 + count] = (uint16_t)str[count];
            count++;
        }
    }

    desc_string[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * count + 2));
    return desc_string;
}

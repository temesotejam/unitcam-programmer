#include <stdbool.h>
#include <stdint.h>
#include "pico/stdlib.h"
#include "hardware/uart.h"
#include "hardware/gpio.h"
#include "tusb.h"

/*
 * Pico 2 W -> M5Stack Unit CAM ESP32 download pads
 * GP0 = UART0 TX -> Unit CAM G3 / U0RXD
 * GP1 = UART0 RX <- Unit CAM G1 / U0TXD
 * GP2 = EN control
 * GP3 = GPIO0 / BOOT control
 *
 * EN and GPIO0 are only pulled LOW or released to high impedance.
 * They are never actively driven HIGH.
 * Unit CAM must use a separate regulated 5V supply.
 */

#define ESP_UART uart0
#define ESP_UART_TX 0
#define ESP_UART_RX 1
#define ESP_EN 2
#define ESP_GPIO0 3
#define DEFAULT_BAUD 115200

static uint32_t current_baud = DEFAULT_BAUD;

static void release_line(uint pin) {
    gpio_set_dir(pin, GPIO_IN);
    gpio_disable_pulls(pin);
}

static void pull_line_low(uint pin) {
    gpio_put(pin, 0);
    gpio_set_dir(pin, GPIO_OUT);
}

static void init_control_lines(void) {
    gpio_init(ESP_EN);
    gpio_init(ESP_GPIO0);
    release_line(ESP_EN);
    release_line(ESP_GPIO0);
}

/*
 * Preliminary direct open-drain-emulated mapping:
 * DTR asserted -> GPIO0 LOW
 * RTS asserted -> EN LOW
 * This is not yet validated as a complete esptool auto-reset sequence.
 */
void tud_cdc_line_state_cb(uint8_t instance, bool dtr, bool rts) {
    (void)instance;
    if (dtr) pull_line_low(ESP_GPIO0);
    else     release_line(ESP_GPIO0);

    if (rts) pull_line_low(ESP_EN);
    else     release_line(ESP_EN);
}

void tud_cdc_line_coding_cb(uint8_t instance, cdc_line_coding_t const *coding) {
    (void)instance;
    if (coding->bit_rate >= 1200 && coding->bit_rate <= 2000000) {
        current_baud = coding->bit_rate;
        uart_set_baudrate(ESP_UART, current_baud);
    }
}

int main(void) {
    init_control_lines();

    uart_init(ESP_UART, DEFAULT_BAUD);
    gpio_set_function(ESP_UART_TX, GPIO_FUNC_UART);
    gpio_set_function(ESP_UART_RX, GPIO_FUNC_UART);
    uart_set_format(ESP_UART, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(ESP_UART, true);

    tusb_init();

    uint8_t usb_to_uart[128];
    uint8_t uart_to_usb[128];

    while (true) {
        tud_task();

        /* USB CDC -> ESP32 UART */
        while (tud_cdc_available()) {
            uint32_t n = tud_cdc_read(usb_to_uart, sizeof(usb_to_uart));
            if (n) {
                uart_write_blocking(ESP_UART, usb_to_uart, n);
            }
        }

        /* ESP32 UART -> USB CDC.
           Do not gate this on DTR: DTR is also used to control ESP32 GPIO0.
           Requiring DTR would suppress boot logs in normal-boot mode. */
        uint32_t count = 0;
        while (count < sizeof(uart_to_usb) && uart_is_readable(ESP_UART)) {
            uart_to_usb[count++] = (uint8_t)uart_getc(ESP_UART);
        }

        if (count && tud_ready() && tud_cdc_write_available()) {
            uint32_t written = tud_cdc_write(uart_to_usb, count);
            (void)written;
            tud_cdc_write_flush();
        }
    }
}

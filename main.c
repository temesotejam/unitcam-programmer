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
#define BRIDGE_CHUNK 64

static void release_line(uint pin) {
    gpio_put(pin, 0);              // preload output latch LOW before changing direction
    gpio_set_dir(pin, GPIO_IN);    // high impedance; external pull-up defines HIGH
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
 * This mapping is for manual validation; automatic esptool reset sequencing
 * still requires end-to-end testing.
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
        uart_set_baudrate(ESP_UART, coding->bit_rate);
    }
}

int main(void) {
    init_control_lines();

    uart_init(ESP_UART, DEFAULT_BAUD);
    gpio_set_function(ESP_UART_TX, GPIO_FUNC_UART);
    gpio_set_function(ESP_UART_RX, GPIO_FUNC_UART);
    uart_set_format(ESP_UART, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(ESP_UART, true);

    /* Discard any bytes accumulated while the bridge was starting. */
    while (uart_is_readable(ESP_UART)) {
        (void)uart_getc(ESP_UART);
    }

    tusb_init();

    uint8_t usb_to_uart[BRIDGE_CHUNK];
    uint8_t uart_to_usb[BRIDGE_CHUNK];

    while (true) {
        tud_task();

        /* USB CDC -> ESP32 UART. Blocking writes preserve byte order. */
        while (tud_cdc_available()) {
            uint32_t n = tud_cdc_read(usb_to_uart, sizeof(usb_to_uart));
            if (n != 0) {
                uart_write_blocking(ESP_UART, usb_to_uart, n);
            }
        }

        /*
         * ESP32 UART -> USB CDC.
         * Never remove bytes from the UART FIFO unless the USB CDC TX buffer
         * has room for them. This prevents silent loss when USB is back-pressured.
         * DTR is deliberately not used as a data-path enable: it controls GPIO0.
         */
        if (tud_cdc_connected() && tud_ready()) {
            uint32_t room = tud_cdc_write_available();
            if (room > sizeof(uart_to_usb)) {
                room = sizeof(uart_to_usb);
            }

            uint32_t count = 0;
            while (count < room && uart_is_readable(ESP_UART)) {
                uart_to_usb[count++] = (uint8_t)uart_getc(ESP_UART);
            }

            if (count != 0) {
                uint32_t written = tud_cdc_write(uart_to_usb, count);
                if (written < count) {
                    /* Should not occur because count was bounded by available room. */
                    for (uint32_t i = written; i < count; ++i) {
                        while (!uart_is_writable(ESP_UART)) {
                            tud_task();
                        }
                        uart_putc_raw(ESP_UART, uart_to_usb[i]);
                    }
                }
                tud_cdc_write_flush();
            }
        } else {
            /* No host is listening: drain RX to prevent FIFO overrun. */
            while (uart_is_readable(ESP_UART)) {
                (void)uart_getc(ESP_UART);
            }
        }
    }
}

#include <stdbool.h>
#include <stdint.h>
#include "pico/stdlib.h"
#include "hardware/uart.h"
#include "hardware/gpio.h"
#include "tusb.h"

/* Pico 2 W -> Unit CAM: GP0 TX->G3 RXD0, GP1 RX<-G1 TXD0,
   GP2->EN, GP3->GPIO0. Control pins are LOW-or-high-Z only. */

#define ESP_UART uart0
#define ESP_UART_TX 0
#define ESP_UART_RX 1
#define ESP_EN 2
#define ESP_GPIO0 3
#define DEFAULT_BAUD 115200
#define BRIDGE_CHUNK 64

static void release_line(uint pin) {
    gpio_put(pin, 0);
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

/* Preliminary manual mapping; full esptool auto-reset still needs validation. */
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

    while (uart_is_readable(ESP_UART)) (void)uart_getc(ESP_UART);

    tusb_init();

    uint8_t usb_to_uart[BRIDGE_CHUNK];
    uint8_t uart_to_usb[BRIDGE_CHUNK];

    while (true) {
        tud_task();

        /* Host USB CDC -> ESP UART */
        while (tud_cdc_available()) {
            uint32_t n = tud_cdc_read(usb_to_uart, sizeof(usb_to_uart));
            if (n) uart_write_blocking(ESP_UART, usb_to_uart, n);
        }

        /*
         * ESP UART -> host USB CDC.
         * Use USB configured state, NOT tud_cdc_connected(): the latter follows
         * the host DTR state, which is also assigned to ESP GPIO0/BOOT.
         * Do not consume UART bytes until CDC TX has sufficient room.
         */
        if (tud_ready()) {
            uint32_t room = tud_cdc_write_available();
            if (room > sizeof(uart_to_usb)) room = sizeof(uart_to_usb);

            uint32_t count = 0;
            while (count < room && uart_is_readable(ESP_UART)) {
                uart_to_usb[count++] = (uint8_t)uart_getc(ESP_UART);
            }

            if (count) {
                uint32_t written = tud_cdc_write(uart_to_usb, count);
                (void)written; /* count was bounded by write_available */
                tud_cdc_write_flush();
            }
        } else {
            while (uart_is_readable(ESP_UART)) (void)uart_getc(ESP_UART);
        }
    }
}

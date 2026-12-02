#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/uart.h"
#include "hardware/gpio.h"
#include "tusb.h"

/*
 * UART SELF-TEST firmware for Raspberry Pi Pico 2 W.
 *
 * Required bench wiring:
 *   GP0 (UART0 TX) --- jumper --- GP1 (UART0 RX)
 * Unit CAM must be disconnected from GP0/GP1 during this test.
 *
 * USB CDC prints the result. UART0 is fixed at 115200 8N1.
 * GP2 (EN) and GP3 (GPIO0) are released high-impedance for safety.
 */

#define TEST_UART uart0
#define TEST_TX_PIN 0
#define TEST_RX_PIN 1
#define ESP_EN_PIN 2
#define ESP_GPIO0_PIN 3
#define TEST_BAUD 115200
#define TEST_LEN 16

static void release_pin(uint pin) {
    gpio_put(pin, 0);
    gpio_set_dir(pin, GPIO_IN);
    gpio_disable_pulls(pin);
}

void tud_cdc_line_state_cb(uint8_t instance, bool dtr, bool rts) {
    (void)instance;
    (void)dtr;
    (void)rts;
    /* Diagnostic build never toggles EN or GPIO0. */
}

static void usb_print(const char *s) {
    if (!tud_ready()) return;
    uint32_t len = (uint32_t)strlen(s);
    while (len) {
        tud_task();
        uint32_t room = tud_cdc_write_available();
        if (!room) continue;
        uint32_t n = len < room ? len : room;
        uint32_t written = tud_cdc_write((const uint8_t *)s, n);
        s += written;
        len -= written;
        tud_cdc_write_flush();
    }
}

static void run_test(void) {
    uint8_t tx[TEST_LEN];
    uint8_t rx[TEST_LEN];
    for (unsigned i = 0; i < TEST_LEN; ++i) tx[i] = 0x55;

    while (uart_is_readable(TEST_UART)) (void)uart_getc(TEST_UART);
    uart_write_blocking(TEST_UART, tx, TEST_LEN);

    absolute_time_t deadline = make_timeout_time_ms(100);
    unsigned count = 0;
    while (!time_reached(deadline) && count < TEST_LEN) {
        while (uart_is_readable(TEST_UART) && count < TEST_LEN) {
            rx[count++] = (uint8_t)uart_getc(TEST_UART);
        }
        tight_loop_contents();
    }

    char line[256];
    unsigned pos = 0;
    bool pass = count == TEST_LEN;
    for (unsigned i = 0; i < count; ++i) {
        if (rx[i] != 0x55) pass = false;
    }

    pos += (unsigned)snprintf(line + pos, sizeof(line) - pos,
        "\r\nUART0 LOOPBACK: %s\r\nTX=%u bytes, RX=%u bytes\r\nRX:",
        pass ? "PASS" : "FAIL", TEST_LEN, count);

    for (unsigned i = 0; i < count && pos + 5 < sizeof(line); ++i) {
        pos += (unsigned)snprintf(line + pos, sizeof(line) - pos,
            "%s%02X", i ? " " : " ", rx[i]);
    }
    pos += (unsigned)snprintf(line + pos, sizeof(line) - pos, "\r\n");
    usb_print(line);
}

int main(void) {
    gpio_init(ESP_EN_PIN);
    gpio_init(ESP_GPIO0_PIN);
    release_pin(ESP_EN_PIN);
    release_pin(ESP_GPIO0_PIN);

    uart_init(TEST_UART, TEST_BAUD);
    gpio_set_function(TEST_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(TEST_RX_PIN, GPIO_FUNC_UART);
    uart_set_format(TEST_UART, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(TEST_UART, true);

    tusb_init();

    while (true) {
        tud_task();
        if (tud_ready()) {
            usb_print("\r\nPico 2 W UART diagnostic ready. GP0-TX must be jumpered to GP1-RX.\r\n");
            run_test();
            sleep_ms(2000);
        } else {
            sleep_ms(10);
        }
    }
}

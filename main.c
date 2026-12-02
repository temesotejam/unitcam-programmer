#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/uart.h"
#include "hardware/gpio.h"
#include "tusb.h"

/*
 * UART TX electrical test for Pico 2 W.
 * GP0 = UART0 TX. GP1 is not used.
 * GP2 (EN) and GP3 (GPIO0) remain high-impedance.
 *
 * It alternates UART bytes 0x00 and 0xFF in long bursts.
 * A multimeter on DC volts should show a low average during 0x00
 * and a high average during 0xFF. This is only a coarse activity check,
 * not a substitute for an oscilloscope or logic analyzer.
 *
 * IMPORTANT: Disconnect Unit CAM power AND disconnect GP0-to-CAM-G3
 * before running the standalone TX test to avoid back-powering the target.
 */

#define TEST_UART uart0
#define TX_PIN 0
#define RX_PIN 1
#define EN_PIN 2
#define BOOT_PIN 3
#define TEST_BAUD 115200
#define BURST_MS 1500
#define BURST_BYTES 12000

static void release_pin(uint pin) {
    gpio_put(pin, 0);
    gpio_set_dir(pin, GPIO_IN);
    gpio_disable_pulls(pin);
}

void tud_cdc_line_state_cb(uint8_t instance, bool dtr, bool rts) {
    (void)instance;
    (void)dtr;
    (void)rts;
    /* Test firmware does not operate EN or BOOT. */
}

static void usb_write_text(const char *s) {
    uint32_t left = (uint32_t)strlen(s);
    while (left && tud_ready()) {
        tud_task();
        uint32_t room = tud_cdc_write_available();
        if (!room) continue;
        uint32_t n = left < room ? left : room;
        uint32_t sent = tud_cdc_write((const uint8_t *)s, n);
        s += sent;
        left -= sent;
        tud_cdc_write_flush();
    }
}

static void send_pattern(uint8_t value) {
    uint8_t block[64];
    memset(block, value, sizeof(block));
    absolute_time_t deadline = make_timeout_time_ms(BURST_MS);
    while (!time_reached(deadline)) {
        uart_write_blocking(TEST_UART, block, sizeof(block));
        tud_task();
    }
    uart_tx_wait_blocking(TEST_UART);
}

int main(void) {
    gpio_init(EN_PIN);
    gpio_init(BOOT_PIN);
    release_pin(EN_PIN);
    release_pin(BOOT_PIN);

    uart_init(TEST_UART, TEST_BAUD);
    gpio_set_function(TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(RX_PIN, GPIO_FUNC_UART);
    uart_set_format(TEST_UART, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(TEST_UART, true);

    tusb_init();

    while (true) {
        tud_task();
        if (!tud_ready()) {
            sleep_ms(10);
            continue;
        }

        usb_write_text("\r\nUART TX VOLTAGE TEST READY\r\n"
                       "GP0 TX: alternating 0x00 and 0xFF bursts at 115200 8N1.\r\n"
                       "Meter GP0-to-GND. Expect LOW average then HIGH average.\r\n");

        usb_write_text("PHASE 1: sending 0x00 for 1.5 s; meter should read low average.\r\n");
        send_pattern(0x00);
        sleep_ms(300);

        usb_write_text("PHASE 2: sending 0xFF for 1.5 s; meter should read high average.\r\n");
        send_pattern(0xFF);
        sleep_ms(300);
    }
}

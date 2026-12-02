#include <stdbool.h>
#include <stdint.h>
#include "pico/stdlib.h"
#include "hardware/uart.h"
#include "hardware/gpio.h"
#include "tusb.h"

/*
 * Pico 2 W USB CDC <-> ESP32 UART bridge.
 * GP0 UART0 TX -> Unit CAM G3 / U0RXD
 * GP1 UART0 RX <- Unit CAM G1 / U0TXD
 * GP2 -> EN (LOW or high-Z only)
 * GP3 -> GPIO0 / BOOT (LOW or high-Z only)
 *
 * Unit CAM uses its own regulated 5V supply. Grounds are common.
 */

#define ESP_UART uart0
#define UART_TX_PIN 0
#define UART_RX_PIN 1
#define EN_PIN 2
#define BOOT_PIN 3
#define DEFAULT_BAUD 115200
#define RB_SIZE 1024u
#define RB_MASK (RB_SIZE - 1u)

#if (RB_SIZE & (RB_SIZE - 1u)) != 0
#error "RB_SIZE must be a power of two"
#endif

typedef struct {
    uint8_t data[RB_SIZE];
    volatile uint32_t head;
    volatile uint32_t tail;
} ring_t;

static ring_t usb_to_uart;
static ring_t uart_to_usb;

static inline uint32_t rb_count(const ring_t *r) {
    return r->head - r->tail;
}
static inline uint32_t rb_space(const ring_t *r) {
    return RB_SIZE - rb_count(r);
}
static uint32_t rb_write(ring_t *r, const uint8_t *src, uint32_t n) {
    uint32_t space = rb_space(r);
    if (n > space) n = space;
    for (uint32_t i = 0; i < n; ++i) {
        r->data[r->head & RB_MASK] = src[i];
        r->head++;
    }
    return n;
}
static uint32_t rb_read(ring_t *r, uint8_t *dst, uint32_t n) {
    uint32_t count = rb_count(r);
    if (n > count) n = count;
    for (uint32_t i = 0; i < n; ++i) {
        dst[i] = r->data[r->tail & RB_MASK];
        r->tail++;
    }
    return n;
}

/* Open-drain emulation: pull LOW or release to high impedance. Never drive HIGH. */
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
    gpio_init(EN_PIN);
    gpio_init(BOOT_PIN);
    release_line(EN_PIN);
    release_line(BOOT_PIN);
}

/*
 * Manual mapping already bench-tested:
 * DTR asserted -> GPIO0 LOW; RTS asserted -> EN LOW.
 * Full esptool auto-reset sequence remains to be validated.
 */
void tud_cdc_line_state_cb(uint8_t instance, bool dtr, bool rts) {
    (void)instance;
    if (dtr) pull_line_low(BOOT_PIN);
    else     release_line(BOOT_PIN);
    if (rts) pull_line_low(EN_PIN);
    else     release_line(EN_PIN);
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
    gpio_set_function(UART_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(UART_RX_PIN, GPIO_FUNC_UART);
    uart_set_format(ESP_UART, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(ESP_UART, true);

    while (uart_is_readable(ESP_UART)) (void)uart_getc(ESP_UART);

    tusb_init();

    uint8_t temp[128];

    while (true) {
        tud_task();

        /* USB CDC -> ring buffer. Do not require DTR: DTR controls BOOT. */
        if (tud_ready()) {
            uint32_t avail = tud_cdc_available();
            uint32_t space = rb_space(&usb_to_uart);
            if (avail > sizeof(temp)) avail = sizeof(temp);
            if (avail > space) avail = space;
            if (avail) {
                uint32_t n = tud_cdc_read(temp, avail);
                rb_write(&usb_to_uart, temp, n);
            }
        }

        /* Ring buffer -> UART, using non-blocking FIFO writes. */
        while (rb_count(&usb_to_uart) && uart_is_writable(ESP_UART)) {
            uint8_t b;
            rb_read(&usb_to_uart, &b, 1);
            uart_putc_raw(ESP_UART, b);
        }

        /* UART -> ring buffer. Preserve data until USB can accept it. */
        uint32_t rx_space = rb_space(&uart_to_usb);
        while (rx_space && uart_is_readable(ESP_UART)) {
            uint8_t b = (uint8_t)uart_getc(ESP_UART);
            rb_write(&uart_to_usb, &b, 1);
            rx_space--;
        }

        /* Ring buffer -> USB CDC. Use tud_ready(), not DTR/connected state. */
        if (tud_ready() && rb_count(&uart_to_usb)) {
            uint32_t room = tud_cdc_write_available();
            uint32_t count = rb_count(&uart_to_usb);
            if (count > room) count = room;
            if (count > sizeof(temp)) count = sizeof(temp);
            if (count) {
                rb_read(&uart_to_usb, temp, count);
                uint32_t written = tud_cdc_write(temp, count);
                if (written < count) {
                    /* Return unwritten bytes to the front in original order. */
                    uart_to_usb.tail -= (count - written);
                    for (uint32_t i = 0; i < count - written; ++i) {
                        uart_to_usb.data[(uart_to_usb.tail + i) & RB_MASK] = temp[written + i];
                    }
                }
                tud_cdc_write_flush();
            }
        }
    }
}

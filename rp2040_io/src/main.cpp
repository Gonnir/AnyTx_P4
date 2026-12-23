// AnyTx I/O expander, Waveshare RP2040-Zero. Sends the state of 14 buttons (GP2..GP15) and 4 potentiometers (GP26..GP29) at 200 Hz
// on GP0, in CRC-protected frames (shared/iox.h). Nothing to configure here: functions and calibration are handled by the AnyTx menu.
//
// The board's LED (GP16): faint green blinking = running and sending; blue = at least one button pressed (so the wiring can be
// checked without AnyTx). The state can be read on the USB serial port (115200) five times a second.
#include <Arduino.h>
#include "USB/PluggableUSBSerial.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/uart.h"
#include "hardware/watchdog.h"
#include "pico/time.h"
#include "iox.h"

static const uint TX_GPIO = 0, LED_GPIO = 16;

// ── WS2812 with PIO: 800 kHz, 10 cycles per bit (T1 = 2, T2 = 5, T3 = 3; the ws2812 program of pico-examples) ──
static const uint16_t WS_CODE[] = { 0x6221, 0x1123, 0x1400, 0xA442 };
static const pio_program_t WS_PROG = { WS_CODE, 4, -1 };
static void led_begin() {
    uint off = pio_add_program(pio0, &WS_PROG);
    pio_gpio_init(pio0, LED_GPIO);
    pio_sm_set_consecutive_pindirs(pio0, 0, LED_GPIO, 1, true);
    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, off, off + 3);
    sm_config_set_sideset(&c, 1, false, false);
    sm_config_set_sideset_pins(&c, LED_GPIO);
    sm_config_set_out_shift(&c, false, true, 24);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / 8000000.0f);
    pio_sm_init(pio0, 0, off, &c);
    pio_sm_set_enabled(pio0, 0, true);
}
static void led(uint8_t r, uint8_t g, uint8_t b) {
    static uint32_t last = 0xFFFFFFFF;
    uint32_t v = ((uint32_t)r << 24) | ((uint32_t)g << 16) | ((uint32_t)b << 8);        // the RP2040-Zero's LED uses RGB order
    if (v == last || pio_sm_is_tx_fifo_full(pio0, 0)) return;
    last = v; pio_sm_put(pio0, 0, v);
}

static IoxState g_s;
static uint64_t g_next;

void setup() {
    _SerialUSB.begin(115200);
    uart_init(uart0, IOX_BAUD);
    gpio_set_function(TX_GPIO, GPIO_FUNC_UART);
    for (uint i = 0; i < IOX_BTNS; i++) {
        _gpio_init(IOX_BTN_GPIO0 + i); gpio_set_dir(IOX_BTN_GPIO0 + i, GPIO_IN); gpio_pull_up(IOX_BTN_GPIO0 + i);
    }
    adc_init();
    for (uint i = 0; i < IOX_ADCS; i++) adc_gpio_init(IOX_ADC_GPIO0 + i);
    led_begin();
    g_s.fw = IOX_FW;
    g_next = time_us_64();
    watchdog_enable(1000, true);
}

void loop() {
    // The ADC is averaged in the free time before the frame: 4 * 64 samples * 2 µs = 0.5 ms, noise drops to 1/8.
    if ((int64_t)(time_us_64() - (g_next - 700)) < 0) return;
    for (uint i = 0; i < IOX_ADCS; i++) {
        adc_select_input(i); (void)adc_read();                 // the first sample after switching the input is dropped
        uint32_t sum = 0; for (int k = 0; k < 64; k++) sum += adc_read();
        g_s.adc[i] = (uint16_t)(sum / 8);
    }
    while ((int64_t)(time_us_64() - g_next) < 0) {}
    g_next += IOX_PERIOD_US;
    if ((int64_t)(time_us_64() - g_next) > 50000) g_next = time_us_64();   // no catching up after a long stall

    g_s.buttons = (uint16_t)((~gpio_get_all() >> IOX_BTN_GPIO0) & ((1u << IOX_BTNS) - 1));
    g_s.seq++;
    uint8_t f[IOX_FRAME_LEN];
    uart_write_blocking(uart0, f, iox_encode(g_s, f));         // 18 bytes into the 32-byte FIFO: does not block
    watchdog_update();

    if (g_s.buttons) led(0, 0, 24); else led(0, (g_s.seq & 0x80) ? 12 : 2, 0);
    static uint8_t div = 0;
    if (++div >= 40) {
        div = 0;
        if (_SerialUSB) {
            char b[96]; int n = snprintf(b, sizeof b, "btn %04X  pot %5u %5u %5u %5u\r\n", g_s.buttons, g_s.adc[0], g_s.adc[1], g_s.adc[2], g_s.adc[3]);
            uint32_t sent; _SerialUSB.send_nb((uint8_t*)b, (uint32_t)n, &sent);      // does not wait for the PC
        }
    }
}

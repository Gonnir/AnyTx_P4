// ═══════════════════════════════════════════════════════════════════════════════
//  Display diagnostics (JC4880P443): without LVGL and AnyTx.
//  - Serial log (USB-C "FULL SPEED" port, 115200): chip rev, PSRAM, the result of every step.
//  - Backlight 100 %, then the whole picture every 2 s: red, green, blue, white, colour bars.
//  - Prints the coordinates on touch (GT911).
// ═══════════════════════════════════════════════════════════════════════════════
#include <Arduino.h>
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_ldo_regulator.h"
#include "esp_heap_caps.h"
#include "esp_chip_info.h"
#include "hw/p4/st7701/esp_lcd_st7701.h"
#include "board_pins.h"
#include "hw/i2c_bus.h"

// The log goes to BOTH serial outputs: UART0 (the board's "USB UART" / CH340 port) and the P4's own USB-Serial/JTAG.
struct Both : public Print {
    size_t write(uint8_t c) override { Serial0.write(c); Serial.write(c); return 1; }
    size_t write(const uint8_t* b, size_t n) override { Serial0.write(b, n); Serial.write(b, n); return n; }
} LOG;

static esp_lcd_panel_handle_t panel = nullptr;
static uint16_t* band = nullptr;
static const int W = 480, H = 800, BH = 40;
static volatile bool done = true;
static bool IRAM_ATTR trans_done(esp_lcd_panel_handle_t, esp_lcd_dpi_panel_event_data_t*, void*) { done = true; return false; }

#define STEP(x) do { esp_err_t e_ = (x); LOG.printf("  %-60s -> %s\n", #x, esp_err_to_name(e_)); if (e_ != ESP_OK) return false; } while (0)

static bool lcd_init() {
    esp_ldo_channel_handle_t ldo = nullptr;
    esp_ldo_channel_config_t lc = {}; lc.chan_id = LCD_DSI_LDO_CHAN; lc.voltage_mv = LCD_DSI_LDO_MV;
    STEP(esp_ldo_acquire_channel(&lc, &ldo));
    esp_lcd_dsi_bus_handle_t bus = nullptr;
    esp_lcd_dsi_bus_config_t bc = ST7701_PANEL_BUS_DSI_2CH_CONFIG();
    STEP(esp_lcd_new_dsi_bus(&bc, &bus));
    esp_lcd_panel_io_handle_t io = nullptr;
    esp_lcd_dbi_io_config_t dbi = ST7701_PANEL_IO_DBI_CONFIG();
    STEP(esp_lcd_new_panel_io_dbi(bus, &dbi, &io));
    esp_lcd_dpi_panel_config_t dpi = ST7701_480_360_PANEL_60HZ_DPI_CONFIG(LCD_COLOR_PIXEL_FORMAT_RGB565);
    st7701_vendor_config_t vc = {};
    vc.mipi_config.dsi_bus = bus; vc.mipi_config.dpi_config = &dpi; vc.flags.use_mipi_interface = 1;
    esp_lcd_panel_dev_config_t pc = {};
    pc.reset_gpio_num = PIN_LCD_RST; pc.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB; pc.bits_per_pixel = 16; pc.vendor_config = &vc;
    STEP(esp_lcd_new_panel_st7701(io, &pc, &panel));
    STEP(esp_lcd_panel_reset(panel));
    STEP(esp_lcd_panel_init(panel));
    esp_lcd_dpi_panel_event_callbacks_t cbs = {}; cbs.on_color_trans_done = trans_done;
    STEP(esp_lcd_dpi_panel_register_event_callbacks(panel, &cbs, nullptr));
    return true;
}

static void fill(uint16_t (*colour)(int x, int y)) {
    for (int y0 = 0; y0 < H; y0 += BH) {
        for (int y = 0; y < BH; y++) for (int x = 0; x < W; x++) band[y * W + x] = colour(x, y0 + y);
        uint32_t t = millis(); while (!done && millis() - t < 100) delay(1);
        done = false;
        if (esp_lcd_panel_draw_bitmap(panel, 0, y0, W, y0 + BH, band) != ESP_OK) done = true;
    }
    uint32_t t = millis(); while (!done && millis() - t < 100) delay(1);
}
static uint16_t c_red(int, int)   { return 0xF800; }
static uint16_t c_green(int, int) { return 0x07E0; }
static uint16_t c_blue(int, int)  { return 0x001F; }
static uint16_t c_white(int, int) { return 0xFFFF; }
static uint16_t c_bars(int x, int y) { static const uint16_t c[8] = { 0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F, 0x0000 }; return (y < 40) ? 0xFFFF : c[x * 8 / W]; }

static i2c_master_dev_handle_t tp = nullptr;

void setup() {
    Serial0.begin(115200);
    Serial.begin(115200);
    // Sign of life regardless of the polarity: the backlight pin flashes at 2 Hz for 3 s
    pinMode(PIN_LCD_BL, OUTPUT);
    for (int i = 0; i < 6; i++) { digitalWrite(PIN_LCD_BL, i & 1); delay(250); LOG.printf("blink %d\n", i); }
    esp_chip_info_t ci; esp_chip_info(&ci);
    LOG.println("\n=== AnyTx JC4880P443 display test ===");
    LOG.printf("chip rev v%d.%d, cores %d, PSRAM %u bytes, flash %u bytes\n", ci.revision / 100, ci.revision % 100, ci.cores,
                  (unsigned)ESP.getPsramSize(), (unsigned)ESP.getFlashChipSize());

    pinMode(PIN_LCD_BL, OUTPUT); digitalWrite(PIN_LCD_BL, HIGH);
    LOG.println("backlight GPIO23 = HIGH (the screen should glow even before the panel starts)");

    LOG.println("panel init:");
    bool ok = lcd_init();
    LOG.println(ok ? "panel init OK" : "panel init FAILED");
    band = (uint16_t*)heap_caps_aligned_alloc(64, W * BH * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (!band) band = (uint16_t*)heap_caps_aligned_alloc(64, W * BH * 2, MALLOC_CAP_SPIRAM);
    LOG.printf("band buffer %p\n", band);
    if (!ok || !band) panel = nullptr;

    for (uint8_t a : { (uint8_t)0x5D, (uint8_t)0x14 }) if (i2c_probe(a)) { tp = i2c_dev(a); LOG.printf("touch GT911 at 0x%02X\n", a); break; }
    if (!tp) LOG.println("touch: GT911 NOT found on I2C (SDA 7 / SCL 8)");
}

void loop() {
    static uint32_t last = 0; static int k = 0;
    if (millis() - last >= 2000) {
        last = millis();
        static const char* const N[5] = { "RED", "GREEN", "BLUE", "WHITE", "COLOUR BARS" };
        static uint16_t (*const F[5])(int, int) = { c_red, c_green, c_blue, c_white, c_bars };
        LOG.printf("[%lu ms] %s\n", (unsigned long)millis(), panel ? N[k] : "(no panel)");
        if (panel) fill(F[k]);
        k = (k + 1) % 5;
    }
    if (tp) {
        uint8_t reg[2] = { 0x81, 0x4E }, st = 0;
        if (i2c_write_read(tp, reg, 2, &st, 1) && (st & 0x80)) {
            if ((st & 0x0F) > 0) {
                uint8_t r2[2] = { 0x81, 0x50 }, p[4];
                if (i2c_write_read(tp, r2, 2, p, 4)) LOG.printf("touch x=%d y=%d\n", p[0] | (p[1] << 8), p[2] | (p[3] << 8));
            }
            uint8_t clr[3] = { 0x81, 0x4E, 0 }; i2c_write(tp, clr, 3);
        }
    }
    delay(20);
}

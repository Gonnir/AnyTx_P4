// ═══════════════════════════════════════════════════════════════════════════════
//  Display (ST7701, MIPI-DSI 2 lanes, 480x800) + touch (GT911) + LVGL 9 port
//
//  - The DSI PHY is powered from channel 3 of the internal LDO (2.5 V), as in the manufacturer's example.
//  - The panel's frame buffer (480x800 RGB565) is in PSRAM; LVGL draws in PARTIAL mode into two
//    band buffers in PSRAM, the flush copies the changed area into the
//    frame (esp_lcd_panel_draw_bitmap), completion is signalled by the DPI "color_trans_done" event.
//  - Portrait orientation, no rotation: the UI was made natively for 480x800.
//  - The ST7701 initialisation commands are in the manufacturer's driver (hw/st7701/, Apache-2.0, Espressif).
// ═══════════════════════════════════════════════════════════════════════════════
#include "../log.h"
#include <Arduino.h>
#include <lvgl.h>
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_ldo_regulator.h"
#include "esp_heap_caps.h"
#include "st7701/esp_lcd_st7701.h"
#include "board_pins.h"
#include "../display.h"
#include "esp_cache.h"
#include <string.h>
#include "../i2c_bus.h"
#include "../../app/panel_prefs.h"

static esp_lcd_panel_handle_t g_panel = nullptr;
static lv_display_t*          g_disp  = nullptr;
static const int              BAND_H  = 80;            // band buffer: 480x80 pixels, two of them (while one is being copied it draws into the other), in PSRAM

static bool IRAM_ATTR on_trans_done(esp_lcd_panel_handle_t, esp_lcd_dpi_panel_event_data_t*, void*) {
    if (g_disp) lv_display_flush_ready(g_disp);
    return false;
}
static void flush_cb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    // the end point of draw_bitmap is exclusive (x2+1, y2+1)
    if (esp_lcd_panel_draw_bitmap(g_panel, a->x1, a->y1, a->x2 + 1, a->y2 + 1, px) != ESP_OK) lv_display_flush_ready(d);
}

// ── GT911 ─────────────────────────────────────────────────────────────────────────
static i2c_master_dev_handle_t g_tp = nullptr;
static uint16_t g_tpw = SCREEN_W, g_tph = SCREEN_H;     // the controller's own resolution (from register 0x8048)

static bool gt_read(uint16_t reg, uint8_t* b, size_t n) { uint8_t r[2] = { (uint8_t)(reg >> 8), (uint8_t)reg }; return i2c_write_read(g_tp, r, 2, b, n); }
static void gt_write8(uint16_t reg, uint8_t v) { uint8_t b[3] = { (uint8_t)(reg >> 8), (uint8_t)reg, v }; i2c_write(g_tp, b, 3); }

static void touch_begin() {
    uint8_t addr = i2c_probe(0x5D) ? 0x5D : (i2c_probe(0x14) ? 0x14 : 0);
    if (!addr) { Log.println("touch: GT911 not found on I2C (0x5D / 0x14)"); return; }
    g_tp = i2c_dev(addr);
    uint8_t id[4] = {}, res[4] = {};
    gt_read(0x8140, id, 4);
    if (gt_read(0x8048, res, 4)) {
        uint16_t w = res[0] | (res[1] << 8), h = res[2] | (res[3] << 8);
        if (w >= 100 && w <= 2000 && h >= 100 && h <= 2000) { g_tpw = w; g_tph = h; }
    }
    Log.printf("touch: GT911 '%c%c%c%c' at 0x%02X, %ux%u\n", id[0], id[1], id[2], id[3], addr, g_tpw, g_tph);
}

// One read: 1 = new touch point, 0 = the controller signalled a release, -1 = no new sample.
static int touch_read(int16_t* x, int16_t* y) {
    if (!g_tp) return -1;
    uint8_t st = 0;
    if (!gt_read(0x814E, &st, 1) || !(st & 0x80)) return -1;
    uint8_t n = st & 0x0F; int res = 0;
    if (n > 0 && n <= 5) {
        uint8_t p[8];
        if (gt_read(0x8150, p, 8)) {                    // point 1: x(2) y(2) size(2)
            int rx = p[0] | (p[1] << 8), ry = p[2] | (p[3] << 8);
            // from the controller's resolution to the display's (native portrait direction, no mirroring)
            int sx = rx * SCREEN_W / g_tpw, sy = ry * SCREEN_H / g_tph;
            *x = (int16_t)(sx >= SCREEN_W ? SCREEN_W - 1 : sx); *y = (int16_t)(sy >= SCREEN_H ? SCREEN_H - 1 : sy);
            res = 1;
        } else res = -1;
    }
    gt_write8(0x814E, 0);                               // acknowledging the buffer
    return res;
}
static void touch_cb(lv_indev_t*, lv_indev_data_t* d) {
    static int16_t lx = 0, ly = 0; static bool down = false; static uint32_t lastNew = 0;
    int16_t x, y;
    int r = touch_read(&x, &y);
    if (r == 1) { lx = x; ly = y; down = true; lastNew = millis(); }
    else if (r == 0) down = false;
    else if (down && millis() - lastNew > 150) down = false;   // if the signal of the release got lost
    d->point.x = lx; d->point.y = ly;
    d->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// ── the display's current picture (for the menu transition effect: ui/fx.cpp) ─────────────────────
// The DPI panel's framebuffer always holds the most recently drawn picture; in the menu's event handler, before the new
// state is drawn, this is still the OLD screen. The rows are copied after invalidating the cache
// (the refresh may write PSRAM with DMA2D too, beside the CPU cache).
bool display_grab(uint16_t* dst, int y1, int y2) {
    if (!g_panel || !dst || y1 < 0 || y2 >= SCREEN_H || y2 < y1) return false;
    void* fb = nullptr;
    if (esp_lcd_dpi_panel_get_frame_buffer(g_panel, 1, &fb) != ESP_OK || !fb) return false;
    const size_t row = (size_t)SCREEN_W * 2, total = row * SCREEN_H;
    size_t off = row * (size_t)y1, len = row * (size_t)(y2 - y1 + 1);
    size_t a0 = off & ~(size_t)127, a1 = (off + len + 127) & ~(size_t)127; if (a1 > total) a1 = total;
    esp_cache_msync((uint8_t*)fb + a0, a1 - a0, ESP_CACHE_MSYNC_FLAG_DIR_M2C);
    memcpy((uint8_t*)dst + off, (uint8_t*)fb + off, len);
    return true;
}

// ── backlight ───────────────────────────────────────────────────────────────
void backlight_set(uint8_t percent) { ledcWrite(PIN_LCD_BL, backlight_duty(percent)); }

bool display_reclaim_ram() { return true; }
void display_release_ram() {}                         // the band buffers are in PSRAM to begin with
void display_begin() {
    // DSI PHY power
    esp_ldo_channel_handle_t ldo = nullptr;
    esp_ldo_channel_config_t lc = {}; lc.chan_id = LCD_DSI_LDO_CHAN; lc.voltage_mv = LCD_DSI_LDO_MV;
    if (esp_ldo_acquire_channel(&lc, &ldo) != ESP_OK) Log.println("display: LDO for the DSI PHY failed");

    esp_lcd_dsi_bus_handle_t bus = nullptr;
    esp_lcd_dsi_bus_config_t bc = ST7701_PANEL_BUS_DSI_2CH_CONFIG();
    ESP_ERROR_CHECK(esp_lcd_new_dsi_bus(&bc, &bus));
    esp_lcd_panel_io_handle_t io = nullptr;
    esp_lcd_dbi_io_config_t dbi = ST7701_PANEL_IO_DBI_CONFIG();
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_dbi(bus, &dbi, &io));
    esp_lcd_dpi_panel_config_t dpi = ST7701_480_360_PANEL_60HZ_DPI_CONFIG(LCD_COLOR_PIXEL_FORMAT_RGB565);
    st7701_vendor_config_t vc = {};
    vc.mipi_config.dsi_bus = bus; vc.mipi_config.dpi_config = &dpi; vc.flags.use_mipi_interface = 1;
    esp_lcd_panel_dev_config_t pc = {};
    pc.reset_gpio_num = PIN_LCD_RST; pc.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB; pc.bits_per_pixel = 16; pc.vendor_config = &vc;
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7701(io, &pc, &g_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(g_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(g_panel));
    esp_lcd_dpi_panel_event_callbacks_t cbs = {}; cbs.on_color_trans_done = on_trans_done;
    esp_lcd_dpi_panel_register_event_callbacks(g_panel, &cbs, nullptr);

    ledcAttach(PIN_LCD_BL, 20000, 8);                 // 20 kHz: the hum of the boost converter cannot be heard
    backlight_set(0);

    const size_t band = (size_t)SCREEN_W * BAND_H * 2;
    // The band buffers are in PSRAM: internal RAM (~175 KB at start-up) is needed for the task stacks, the SD DMA and the Wi-Fi /
    // Bluetooth layer talking to the C6. The flush copies into the frame with the CPU, and PSRAM is fast enough for that.
    void* b1 = heap_caps_aligned_alloc(64, band, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    void* b2 = heap_caps_aligned_alloc(64, band, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    g_disp = lv_display_create(SCREEN_W, SCREEN_H);
    lv_display_set_color_format(g_disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(g_disp, b1, b2, band, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(g_disp, flush_cb);

    touch_begin();
    lv_indev_t* in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, touch_cb);
    Log.println("display: ST7701 480x800 MIPI-DSI ready");
}

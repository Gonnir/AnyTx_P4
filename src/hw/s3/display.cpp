// ═══════════════════════════════════════════════════════════════════════════════
//  Kijelző (AXS15231B, QSPI, natívan 320x480) + érintés (I2C 0x3B) + LVGL 9 port, fekvő 480x320
//
//  A vezérlő nem támogat részleges frissítést és hardveres forgatást, ezért:
//  - az LVGL RÉSZLEGES módban rajzol egy kis, belső RAM-ban lévő sávpufferbe (csak a megváltozott területet),
//  - a flush a területet elforgatja és beírja a PSRAM-ban lévő natív képkockába (blit.h),
//  - a frissítés végén a teljes képkocka egyetlen QSPI-átvitellel megy ki.
// ═══════════════════════════════════════════════════════════════════════════════
#include <Arduino.h>
#include <lvgl.h>
#include <Arduino_GFX_Library.h>
#include <esp_heap_caps.h>
#include "board_pins.h"
#include "blit.h"
#include "../display.h"
#include "../i2c_bus.h"
#include "../../app/panel_prefs.h"

static Arduino_GFX* g_panel = nullptr;
static uint16_t*    g_frame = nullptr;         // natív 320x480 RGB565, PSRAM
static uint16_t*    g_tmp   = nullptr;         // az elforgatás munkapuffere, belső RAM
static const int    BAND_H  = 40;              // az LVGL sávpuffer magassága (480x40 pixel, 37,5 KB)

// teljesítménymérő: 2 másodpercenként egy sor a naplóban
static uint32_t perfT0 = 0, perfFrames = 0, perfFlushUs = 0, perfPixels = 0;

static void flush_cb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    blit_region_rotated(g_frame, (const uint16_t*)px, g_tmp, a->x1, a->y1, a->x2, a->y2);
    perfPixels += (uint32_t)((a->x2 - a->x1 + 1) * (a->y2 - a->y1 + 1));
    if (lv_display_flush_is_last(d)) {
        uint32_t t = micros();
        g_panel->draw16bitRGBBitmap(0, 0, g_frame, BLIT_NATIVE_W, BLIT_NATIVE_H);
        perfFlushUs += micros() - t; perfFrames++;
        uint32_t now = millis();
        if (now - perfT0 >= 2000) {
            Serial.printf("display: %u frames in %u ms, %u us/frame QSPI, %u px/frame rendered\n",
                          (unsigned)perfFrames, (unsigned)(now - perfT0), (unsigned)(perfFlushUs / perfFrames), (unsigned)(perfPixels / perfFrames));
            perfT0 = now; perfFrames = perfFlushUs = perfPixels = 0;
        }
    }
    lv_display_flush_ready(d);
}

// ── érintés: a vezérlő a lekérdezés parancsát várja, majd 8 bájtot ad: [1] pontok száma, [2..3] X, [4..5] Y (12 bit) ──
static i2c_master_dev_handle_t g_tp = nullptr;
static bool touch_read(int16_t* x, int16_t* y) {
    static const uint8_t cmd[11] = { 0xB5, 0xAB, 0xA5, 0x5A, 0, 0, 0, 0x08, 0, 0, 0 };
    uint8_t b[8] = {};
    if (!g_tp || !i2c_write(g_tp, cmd, sizeof cmd) || i2c_master_receive(g_tp, b, sizeof b, 50) != ESP_OK) return false;
    if (b[1] == 0 || b[1] > 5) return false;                          // nincs érintés
    int rx = ((b[2] & 0x0F) << 8) | b[3], ry = ((b[4] & 0x0F) << 8) | b[5];   // natív álló: X 0..319, Y 0..479
    if (rx > BLIT_NATIVE_W || ry > BLIT_NATIVE_H) return false;       // érvénytelen minta
    int sx = ry, sy = BLIT_NATIVE_W - rx;                             // fekvő: ugyanaz a leképezés, mint a blit.h-ban
    *x = (int16_t)(sx >= SCREEN_W ? SCREEN_W - 1 : sx); *y = (int16_t)(sy >= SCREEN_H ? SCREEN_H - 1 : sy);
    return true;
}
static void touch_cb(lv_indev_t*, lv_indev_data_t* d) {
    static int16_t lx = 0, ly = 0; static uint8_t miss = 2;
    int16_t x, y;
    if (touch_read(&x, &y)) { lx = x; ly = y; miss = 0; d->state = LV_INDEV_STATE_PRESSED; }
    else if (miss < 2) { miss++; d->state = LV_INDEV_STATE_PRESSED; }  // egy-két hibás olvasás nem szakítja meg a húzást
    else d->state = LV_INDEV_STATE_RELEASED;
    d->point.x = lx; d->point.y = ly;
}

void backlight_set(uint8_t percent) { ledcWrite(PIN_LCD_BL, backlight_duty(percent)); }

// A menüváltási effekthez: a képkocka y1..y2 sorai vissza fekvőbe forgatva. Logikai (x, y) = natív (319 - y, x).
bool display_grab(uint16_t* dst, int y1, int y2) {
    if (!g_frame || !dst || y1 < 0 || y2 >= SCREEN_H || y2 < y1) return false;
    for (int x = 0; x < SCREEN_W; x++) {
        const uint16_t* s = g_frame + (size_t)x * BLIT_NATIVE_W + (BLIT_NATIVE_W - 1 - y1);
        for (int y = y1; y <= y2; y++) dst[(size_t)y * SCREEN_W + x] = *s--;
    }
    return true;
}

void display_begin() {
    Arduino_DataBus* bus = new Arduino_ESP32QSPI(PIN_LCD_CS, PIN_LCD_SCK, PIN_LCD_D0, PIN_LCD_D1, PIN_LCD_D2, PIN_LCD_D3);
    g_panel = new Arduino_AXS15231B(bus, GFX_NOT_DEFINED, 0, false, BLIT_NATIVE_W, BLIT_NATIVE_H);
    if (!g_panel->begin(LCD_QSPI_HZ)) Serial.println("display: panel begin failed");
    g_frame = (uint16_t*)heap_caps_calloc((size_t)BLIT_NATIVE_W * BLIT_NATIVE_H, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    const size_t band = (size_t)SCREEN_W * BAND_H * 2;
    void* buf = heap_caps_malloc(band, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    g_tmp = (uint16_t*)heap_caps_malloc(band, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!g_frame || !buf || !g_tmp) { Serial.println("display: out of memory for the frame / band buffers"); abort(); }
    g_panel->draw16bitRGBBitmap(0, 0, g_frame, BLIT_NATIVE_W, BLIT_NATIVE_H);
    ledcAttach(PIN_LCD_BL, 5000, 8);
    backlight_set(0);                               // az első képkocka után kapcsol be (main.cpp)

    lv_display_t* d = lv_display_create(SCREEN_W, SCREEN_H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, buf, nullptr, band, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);

    g_tp = i2c_dev(TOUCH_I2C_ADDR);
    if (!i2c_probe(TOUCH_I2C_ADDR)) Serial.println("touch: AXS15231B does not answer on I2C 0x3B");
    lv_indev_t* in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, touch_cb);
    Serial.println("display: AXS15231B 480x320 QSPI ready");
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Display (AXS15231B, QSPI, natively 320x480) + touch (I2C 0x3B) + LVGL 9 port, landscape 480x320
//
//  The controller supports neither partial refresh nor hardware rotation, therefore:
//  - LVGL draws in PARTIAL mode into a small band buffer in internal RAM (only the changed area),
//  - the flush rotates the area and writes it into the native frame in PSRAM (blit.h),
//  - at the end of the refresh a separate task sends the whole frame in the background with DMA, using almost no processor time.
//  Two frames alternate: while one goes out LVGL already draws into the other, so two pictures do not get mixed.
// ═══════════════════════════════════════════════════════════════════════════════
#include "../log.h"
#include <Arduino.h>
#include <lvgl.h>
#include <src/display/lv_display_private.h>       // areas waiting before drawing (inv_areas)
#include <Arduino_GFX_Library.h>
#include <esp_heap_caps.h>
#include <esp_cache.h>
#include <esp_memory_utils.h>
#include <esp_async_memcpy.h>
#include <driver/spi_master.h>
#include <driver/gpio.h>
#include "board_pins.h"
#include "blit.h"
#include "../display.h"
#include "../i2c_bus.h"
#include "../../app/panel_prefs.h"

static Arduino_AXS15231B* g_panel = nullptr;
static uint16_t*    g_frame = nullptr;         // we draw into this: native 320x480 RGB565, with swapped bytes, PSRAM
static uint16_t*    g_shown = nullptr;         // this goes (or went last) to the display, PSRAM
// LVGL's band buffer. It walks the elements of the screen again for every band, so the taller it is, the faster the drawing (measured, scrolling:
// internal 16 rows 11, internal 48 rows 15, PSRAM 160 rows 12 frames/s). Starts in internal RAM; if Wi-Fi asks for the room, it moves to PSRAM.
static const int    BAND_H_FAST = 48, BAND_H_PSRAM = 160;
static uint16_t*    g_band  = nullptr;
static lv_display_t* g_disp = nullptr;

// performance meter: one line in the log every 2 seconds
static uint32_t perfT0 = 0, perfFrames = 0, perfFlushUs = 0, perfPixels = 0;

// ── Sending the whole frame ──
// Sent by a separate task while the UI goes on drawing. The DMA copies the next piece of the frame into two small internal buffers while the other one
// goes out on the bus. Sending directly from PSRAM is not possible: the driver reports a lack of data (TX underflow) at every piece.
static spi_device_handle_t g_qspi = nullptr;
static const int PUSH_ROWS = 12, PUSH_N = BLIT_NATIVE_H / PUSH_ROWS;               // 320 * 12 * 2 = 7680 bytes, 0.4 ms
static const size_t PUSH_BYTES = (size_t)BLIT_NATIVE_W * PUSH_ROWS * 2;
static_assert(BLIT_NATIVE_H % PUSH_ROWS == 0, "the frame is not a whole number of pieces");
static uint8_t*             g_out[2] = {};     // the two sending buffers, internal RAM
static async_memcpy_handle_t g_copy = nullptr;
static SemaphoreHandle_t    g_copied = nullptr, g_go = nullptr, g_idle = nullptr;
static const uint16_t* volatile g_todo = nullptr;
static bool IRAM_ATTR copy_done(async_memcpy_handle_t, async_memcpy_event_t*, void*) {
    BaseType_t w = pdFALSE; xSemaphoreGiveFromISR(g_copied, &w); return w == pdTRUE;
}
static void copy_start(uint8_t* dst, const uint8_t* src) {
    if (!g_copy || esp_async_memcpy(g_copy, dst, (void*)src, PUSH_BYTES, copy_done, nullptr) != ESP_OK) { memcpy(dst, src, PUSH_BYTES); xSemaphoreGive(g_copied); }
}
static void push_task(void*) {
    static spi_transaction_ext_t tr[2];
    spi_transaction_t* done;
    for (;;) {
        xSemaphoreTake(g_go, portMAX_DELAY);
        const uint8_t* src = (const uint8_t*)g_todo;
        esp_cache_msync((void*)src, PUSH_BYTES * PUSH_N, ESP_CACHE_MSYNC_FLAG_DIR_C2M);      // the DMA sees PSRAM, not the cache
        copy_start(g_out[0], src);
        g_panel->startWrite(); g_panel->writeAddrWindow(0, 0, BLIT_NATIVE_W, BLIT_NATIVE_H); g_panel->endWrite();
        spi_device_acquire_bus(g_qspi, portMAX_DELAY);
        gpio_set_level((gpio_num_t)PIN_LCD_CS, 0);
        for (int i = 0; i < PUSH_N; i++) {
            xSemaphoreTake(g_copied, portMAX_DELAY);                                   // piece i is in the buffer
            spi_transaction_ext_t& x = tr[i & 1]; x = {};
            x.base.flags = SPI_TRANS_MODE_QIO;
            if (i == 0) { x.base.cmd = 0x32; x.base.addr = 0x003C00; }                 // the first piece carries the command, the others continue it
            else x.base.flags |= SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_DUMMY;
            x.base.tx_buffer = g_out[i & 1]; x.base.length = PUSH_BYTES * 8;
            ESP_ERROR_CHECK(spi_device_queue_trans(g_qspi, &x.base, portMAX_DELAY));
            if (i > 0) spi_device_get_trans_result(g_qspi, &done, portMAX_DELAY);      // the previous one has gone out: its buffer is free
            if (i + 1 < PUSH_N) copy_start(g_out[(i + 1) & 1], src + PUSH_BYTES * (i + 1));
        }
        spi_device_get_trans_result(g_qspi, &done, portMAX_DELAY);
        gpio_set_level((gpio_num_t)PIN_LCD_CS, 1);
        spi_device_release_bus(g_qspi);
        xSemaphoreGive(g_idle);
    }
}
static bool push_begin() {
    spi_device_interface_config_t c = {};
    c.command_bits = 8; c.address_bits = 24; c.mode = 0; c.clock_speed_hz = LCD_QSPI_HZ; c.spics_io_num = -1;
    c.flags = SPI_DEVICE_HALFDUPLEX; c.queue_size = 2;
    if (spi_bus_add_device(SPI2_HOST, &c, &g_qspi) != ESP_OK) return false;
    int khz = 0; spi_device_get_actual_freq(g_qspi, &khz);
    async_memcpy_config_t m = ASYNC_MEMCPY_DEFAULT_CONFIG(); m.backlog = 2;
    if (esp_async_memcpy_install(&m, &g_copy) != ESP_OK) g_copy = nullptr;             // without it the processor copies
    Log.printf("display: QSPI clock %d kHz (asked %d), DMA copy %s\n", khz, LCD_QSPI_HZ / 1000, g_copy ? "on" : "OFF");
    for (uint8_t*& b : g_out) if (!(b = (uint8_t*)heap_caps_aligned_alloc(16, PUSH_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA))) return false;
    g_copied = xSemaphoreCreateCounting(2, 0); g_go = xSemaphoreCreateBinary(); g_idle = xSemaphoreCreateBinary();
    if (!g_copied || !g_go || !g_idle) return false;
    xSemaphoreGive(g_idle);
    return xTaskCreatePinnedToCore(push_task, "push", 3072, nullptr, 4, nullptr, 0) == pdPASS;
}
static void push_frame(const uint16_t* frame) {      // waits for the previous frame, then hands over this one
    xSemaphoreTake(g_idle, portMAX_DELAY);
    g_todo = frame; xSemaphoreGive(g_go);
}

// ── The two frames ──
// We draw into g_frame, g_shown goes to the display. After a swap g_frame is one frame older: before drawing we copy into it what
// changed in the previous picture, except what the new picture overwrites anyway (with scrolling that is the whole area, so there is no copying).
static lv_area_t g_chg[LV_INV_BUF_SIZE]; static int g_nchg = 0;
static void render_start_cb(lv_event_t* e) {
    lv_display_t* d = (lv_display_t*)lv_event_get_target(e);
    for (int i = 0; i < g_nchg; i++) {
        const lv_area_t& a = g_chg[i]; bool covered = false;
        for (uint32_t k = 0; k < d->inv_p && !covered; k++) {
            const lv_area_t& n = d->inv_areas[k];
            covered = !d->inv_area_joined[k] && n.x1 <= a.x1 && n.y1 <= a.y1 && n.x2 >= a.x2 && n.y2 >= a.y2;
        }
        if (covered) continue;
        const size_t nx = BLIT_NATIVE_W - 1 - a.y2, len = (size_t)(a.y2 - a.y1 + 1) * 2;
        for (int x = a.x1; x <= a.x2; x++) memcpy(g_frame + (size_t)x * BLIT_NATIVE_W + nx, g_shown + (size_t)x * BLIT_NATIVE_W + nx, len);
    }
    g_nchg = 0;
    for (uint32_t k = 0; k < d->inv_p; k++) if (!d->inv_area_joined[k]) g_chg[g_nchg++] = d->inv_areas[k];
}

static void flush_cb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    blit_region_rotated<true>(g_frame, (const uint16_t*)px, a->x1, a->y1, a->x2, a->y2);
    perfPixels += (uint32_t)((a->x2 - a->x1 + 1) * (a->y2 - a->y1 + 1));
    if (lv_display_flush_is_last(d)) {
        uint32_t t = micros();
        push_frame(g_frame);
        { uint16_t* t2 = g_frame; g_frame = g_shown; g_shown = t2; }
        perfFlushUs += micros() - t; perfFrames++;
        uint32_t now = millis();
        if (now - perfT0 >= 2000) {
            Log.printf("display: %u frames in %u ms, %u us/frame waiting for QSPI, %u px/frame rendered\n",
                          (unsigned)perfFrames, (unsigned)(now - perfT0), (unsigned)(perfFlushUs / perfFrames), (unsigned)(perfPixels / perfFrames));
            perfT0 = now; perfFrames = perfFlushUs = perfPixels = 0;
        }
    }
    lv_display_flush_ready(d);
}

// ── touch: the controller expects the query command, then gives 8 bytes: [1] number of points, [2..3] X, [4..5] Y (12 bit) ──
static i2c_master_dev_handle_t g_tp = nullptr;
static bool touch_read(int16_t* x, int16_t* y) {
    static const uint8_t cmd[11] = { 0xB5, 0xAB, 0xA5, 0x5A, 0, 0, 0, 0x08, 0, 0, 0 };
    uint8_t b[8] = {};
    if (!g_tp || !i2c_write(g_tp, cmd, sizeof cmd) || i2c_master_receive(g_tp, b, sizeof b, 50) != ESP_OK) return false;
    if (b[1] == 0 || b[1] > 5) return false;                          // no touch
    int rx = ((b[2] & 0x0F) << 8) | b[3], ry = ((b[4] & 0x0F) << 8) | b[5];   // native portrait: X 0..319, Y 0..479
    if (rx > BLIT_NATIVE_W || ry > BLIT_NATIVE_H) return false;       // invalid sample
    int sx = ry, sy = BLIT_NATIVE_W - rx;                             // landscape: the same mapping as in blit.h
    *x = (int16_t)(sx >= SCREEN_W ? SCREEN_W - 1 : sx); *y = (int16_t)(sy >= SCREEN_H ? SCREEN_H - 1 : sy);
    return true;
}
static void touch_cb(lv_indev_t*, lv_indev_data_t* d) {
    static int16_t lx = 0, ly = 0; static uint8_t miss = 2;
    int16_t x, y;
    if (touch_read(&x, &y)) { lx = x; ly = y; miss = 0; d->state = LV_INDEV_STATE_PRESSED; }
    else if (miss < 2) { miss++; d->state = LV_INDEV_STATE_PRESSED; }  // one or two bad reads do not interrupt a drag
    else d->state = LV_INDEV_STATE_RELEASED;
    d->point.x = lx; d->point.y = ly;
}

void backlight_set(uint8_t percent) { ledcWrite(PIN_LCD_BL, backlight_duty(percent)); }

// For the menu transition effect: rows y1..y2 of the frame rotated back to landscape. Logical (x, y) = native (319 - y, x).
bool display_grab(uint16_t* dst, int y1, int y2) {
    if (!g_shown || !dst || y1 < 0 || y2 >= SCREEN_H || y2 < y1) return false;
    for (int x = 0; x < SCREEN_W; x++) {
        const uint16_t* s = g_shown + (size_t)x * BLIT_NATIVE_W + (BLIT_NATIVE_W - 1 - y1);
        for (int y = y1; y <= y2; y++) { const uint16_t v = *s--; dst[(size_t)y * SCREEN_W + x] = (uint16_t)((v << 8) | (v >> 8)); }
    }
    return true;
}

static bool set_band(int rows, uint32_t caps) {
    const size_t bytes = (size_t)SCREEN_W * rows * 2;
    uint16_t* b = (uint16_t*)heap_caps_aligned_alloc(64, bytes, caps);
    if (!b) return false;
    lv_display_set_buffers(g_disp, b, nullptr, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    heap_caps_free(g_band); g_band = b;
    return true;
}
void display_release_ram() {
    if (!g_disp || !g_band || esp_ptr_external_ram(g_band)) return;
    if (set_band(BAND_H_PSRAM, MALLOC_CAP_SPIRAM)) Log.println("display: band buffer moved to PSRAM (room for Wi-Fi)");
}
bool display_reclaim_ram() {
    if (!g_disp || !g_band || !esp_ptr_external_ram(g_band)) return true;
    const size_t need = (size_t)SCREEN_W * BAND_H_FAST * 2;
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < need + 48 * 1024) return false;      // the reserve stays for the others
    if (!set_band(BAND_H_FAST, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) return false;
    Log.println("display: band buffer back in internal RAM");
    return true;
}

void display_begin() {
    Arduino_DataBus* bus = new Arduino_ESP32QSPI(PIN_LCD_CS, PIN_LCD_SCK, PIN_LCD_D0, PIN_LCD_D1, PIN_LCD_D2, PIN_LCD_D3, true);   // true: the bus is taken only for the duration of the command
    g_panel = new Arduino_AXS15231B(bus, GFX_NOT_DEFINED, 0, false, BLIT_NATIVE_W, BLIT_NATIVE_H);
    if (!g_panel->begin(LCD_QSPI_HZ)) Log.println("display: panel begin failed");
    for (uint16_t** f : { &g_frame, &g_shown }) *f = (uint16_t*)heap_caps_aligned_calloc(64, (size_t)BLIT_NATIVE_W * BLIT_NATIVE_H, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA);
    if (!g_frame || !g_shown) { Log.println("display: out of memory for the frame buffers"); abort(); }
    if (!push_begin()) { Log.println("display: QSPI push setup failed"); abort(); }
    push_frame(g_shown);
    ledcAttach(PIN_LCD_BL, 5000, 8);
    backlight_set(0);                               // switched on after the first frame (main.cpp)

    lv_display_t* d = g_disp = lv_display_create(SCREEN_W, SCREEN_H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    if (!set_band(BAND_H_FAST, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) && !set_band(BAND_H_PSRAM, MALLOC_CAP_SPIRAM)) { Log.println("display: out of memory for the band buffer"); abort(); }
    lv_display_set_flush_cb(d, flush_cb);
    lv_display_add_event_cb(d, render_start_cb, LV_EVENT_RENDER_START, nullptr);

    g_tp = i2c_dev(TOUCH_I2C_ADDR);
    if (!i2c_probe(TOUCH_I2C_ADDR)) Log.println("touch: AXS15231B does not answer on I2C 0x3B");
    lv_indev_t* in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, touch_cb);
    Log.println("display: AXS15231B 480x320 QSPI ready");
}

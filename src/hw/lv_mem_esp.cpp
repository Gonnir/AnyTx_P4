// LVGL memóriakezelő az ESP32-höz (LV_STDLIB_CUSTOM).
// A belső RAM gyors, de kevés: az LVGL sok kis objektuma korábban az egészet elfoglalta, és a Wi-Fi indításakor
// nem maradt belső memória (abort). Itt a belső RAM-ból csak addig foglalunk, amíg legalább INTERNAL_RESERVE
// szabad marad; utána a PSRAM-ba kerül minden.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include "lvgl.h"
#include "board_pins.h"

#ifdef LV_USE_STDLIB_MALLOC
#if LV_USE_STDLIB_MALLOC == LV_STDLIB_CUSTOM

static const size_t INTERNAL_RESERVE = BOARD_LV_INTERNAL_RESERVE;   // laponként: board_pins.h

static void* alloc_prefer(size_t size) {
    void* p = nullptr;
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) > INTERNAL_RESERVE + size)
        p = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p;                      // ha a PSRAM tele, nullptr (az LVGL ezt kezeli)
}

extern "C" {
void lv_mem_init(void) {}
void lv_mem_deinit(void) {}
lv_mem_pool_t lv_mem_add_pool(void*, size_t) { return nullptr; }
void lv_mem_remove_pool(lv_mem_pool_t) {}
void* lv_malloc_core(size_t size) { return alloc_prefer(size); }
void* lv_realloc_core(void* p, size_t size) {
    if (!p) return alloc_prefer(size);
    void* q = heap_caps_realloc(p, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);          // a már meglévő blokk helyben maradhat
    return q;
}
void lv_free_core(void* p) { heap_caps_free(p); }
void lv_mem_monitor_core(lv_mem_monitor_t*) {}
lv_result_t lv_mem_test_core(void) { return LV_RESULT_OK; }
}
#endif
#endif

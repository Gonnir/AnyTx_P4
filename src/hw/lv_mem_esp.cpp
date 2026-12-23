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

// Rajzolás közben az LVGL minden elemhez foglal és rögtön fel is szabadít egy-két kis leírót. Ezek egy kis, állandó belső készletből
// jönnek: a heap (zárolás, a PSRAM blokkjainak láncolása) a képkocka idejének jó részét elvitte. Csak a felület taszkja használja.
static const int    POOL_N = 24;
static const size_t POOL_SZ = 192;
static uint8_t  g_pool[POOL_N][POOL_SZ] __attribute__((aligned(8)));
static uint32_t g_poolFree = (1u << POOL_N) - 1;
static bool     g_rendering = false;
void lv_mem_attach(lv_display_t* d) {
    lv_display_add_event_cb(d, [](lv_event_t*) { g_rendering = true; }, LV_EVENT_RENDER_START, nullptr);
    lv_display_add_event_cb(d, [](lv_event_t*) { g_rendering = false; }, LV_EVENT_RENDER_READY, nullptr);
}
static inline bool in_pool(const void* p) { return p >= (void*)g_pool && p < (void*)(g_pool + POOL_N); }

static void* alloc_prefer(size_t size) {
    if (g_rendering && size <= POOL_SZ && g_poolFree) {
        const int i = __builtin_ctz(g_poolFree); g_poolFree &= g_poolFree - 1;
        return g_pool[i];
    }
    void* p = nullptr;
    if (INTERNAL_RESERVE < 512u * 1024u && heap_caps_get_free_size(MALLOC_CAP_INTERNAL) > INTERNAL_RESERVE + size)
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
    if (in_pool(p)) {
        if (size <= POOL_SZ) return p;
        void* n = alloc_prefer(size); if (!n) return nullptr;
        memcpy(n, p, POOL_SZ); lv_free_core(p);
        return n;
    }
    void* q = heap_caps_realloc(p, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);          // a már meglévő blokk helyben maradhat
    return q;
}
void lv_free_core(void* p) {
    if (in_pool(p)) { g_poolFree |= 1u << (((uint8_t*)p - g_pool[0]) / POOL_SZ); return; }
    heap_caps_free(p);
}
void lv_mem_monitor_core(lv_mem_monitor_t*) {}
lv_result_t lv_mem_test_core(void) { return LV_RESULT_OK; }
}
#endif
#endif

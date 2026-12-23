// A program futtatása a PSRAM-ból.
// Az S3 a kódot és az állandó adatokat (betűk, szövegek) a flashből olvassa, 40 MB/s-mal, egy 16 KB-os, a két mag által közösen használt
// gyorsítótáron át: a felület rajzolása idejének nagy részében a processzor a kódra várt. A PSRAM (8 bites, DDR) négyszer gyorsabb.
// Induláskor ezért a teljes programot átmásoljuk a PSRAM-ba, és a címfordító (MMU) lapjait a másolatra állítjuk: a címek nem
// változnak. Az ESP-IDF CONFIG_SPIRAM_XIP_FROM_PSRAM beállítása ugyanezt teszi, de az Arduino előre fordított IDF-jében ki van kapcsolva.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_mmu_map.h>
#include <esp_cache.h>
#include <esp_ota_ops.h>
#include <esp_private/cache_utils.h>
#include <soc/ext_mem_defs.h>
#include <soc/soc.h>
#include "psram_code.h"

extern "C" { extern const char _instruction_reserved_start, _instruction_reserved_end, _rodata_reserved_start, _rodata_reserved_end; }

static const uint32_t PAGE = 0x10000, IDS = SOC_MMU_ENTRY_NUM;
static uint16_t g_ids[128], g_pages[128]; static int g_n = 0;     // belső RAM: a csere alatt sem a flash, sem a PSRAM nem olvasható
static char g_msg[64] = "off";
const char* psram_code_status() { return g_msg; }

static void IRAM_ATTR __attribute__((noinline)) remap() {
    spi_flash_disable_interrupts_caches_and_other_cpu();
    for (int i = 0; i < g_n; i++) ((volatile uint32_t*)DR_REG_MMU_TABLE)[g_ids[i]] = g_pages[i] | SOC_MMU_ACCESS_SPIRAM | SOC_MMU_VALID;
    spi_flash_enable_interrupts_caches_and_other_cpu();           // a gyorsítótárban maradt sorok érvényesek: a másolat azonos
}

void psram_code_begin() {
    const uint32_t t0 = millis();
    esp_ota_get_running_partition();                              // a kód címéből számolja ki, és megjegyzi: a csere előtt kell
    const uint32_t from[2] = { (uint32_t)&_instruction_reserved_start & ~(PAGE - 1), (uint32_t)&_rodata_reserved_start & ~(PAGE - 1) };
    const uint32_t to[2]   = { (uint32_t)&_instruction_reserved_end, (uint32_t)&_rodata_reserved_end };
    int n = 0;
    for (int k = 0; k < 2; k++) n += (int)((to[k] - from[k] + PAGE - 1) / PAGE);
    uint8_t* mem = n <= 128 ? (uint8_t*)heap_caps_aligned_alloc(PAGE, (size_t)n * PAGE, MALLOC_CAP_SPIRAM) : nullptr;
    if (!mem) { snprintf(g_msg, sizeof g_msg, "no room for %d pages, code stays in flash", n); return; }
    int i = 0;
    for (int k = 0; k < 2; k++) for (uint32_t v = from[k]; v < to[k]; v += PAGE, i++) {
        uint32_t* d = (uint32_t*)(mem + (size_t)i * PAGE); const volatile uint32_t* s = (const volatile uint32_t*)v;
        for (uint32_t w = 0; w < PAGE / 4; w++) d[w] = s[w];      // a kód címtartománya csak 32 bitenként olvasható
        esp_paddr_t pa = 0; mmu_target_t tg = MMU_TARGET_FLASH0;
        if (esp_mmu_vaddr_to_paddr(d, &pa, &tg) != ESP_OK || tg != MMU_TARGET_PSRAM0) { heap_caps_free(mem); snprintf(g_msg, sizeof g_msg, "address lookup failed"); return; }
        g_ids[i] = (uint16_t)((v >> 16) & (IDS - 1)); g_pages[i] = (uint16_t)(pa / PAGE);
    }
    if (esp_cache_msync(mem, (size_t)n * PAGE, ESP_CACHE_MSYNC_FLAG_DIR_C2M) != ESP_OK) { heap_caps_free(mem); snprintf(g_msg, sizeof g_msg, "cache sync failed"); return; }
    g_n = n;
    remap();
    snprintf(g_msg, sizeof g_msg, "%d KB runs from PSRAM (%u ms)", n * 64, (unsigned)(millis() - t0));
}

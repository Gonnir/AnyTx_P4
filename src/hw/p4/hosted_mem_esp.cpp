// DMA buffers of ESP-Hosted (the Wi-Fi / Bluetooth layer talking to the C6 over SDIO) into PSRAM.
// In the precompiled Arduino library CONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM is off, so it would request the
// (20+5) x 1600 byte buffer pool in one piece from internal RAM; if there is no contiguous block that large,
// the library stops with an assert (continuous restarts). The P4's SDMMC can DMA into PSRAM (with 128-byte alignment),
// so with the linker's --wrap=transport_util_malloc switch this allocation is redirected here.
#include <esp_heap_caps.h>
#include <stddef.h>

extern "C" {
void* __real_transport_util_malloc(size_t size, int cap);
void* __wrap_transport_util_malloc(size_t size, int cap) {
    if (cap == 1) {                                             // HOSTED_MEM_CAP_DMA
        size_t sz = (size + 127) & ~(size_t)127;                  // whole cache lines: synchronisation does not reach into other data
        void* p = heap_caps_aligned_alloc(128, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
        if (!p) p = heap_caps_aligned_alloc(128, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (p) return p;
    }
    return __real_transport_util_malloc(size, cap);
}
}

// The smaller DMA buffers (e.g. the first configuration message sent to the C6) are allocated through the library's own function
// table (g_hosted_osi_funcs), only from internal DMA RAM; if that fails: assert. The table is in the
// same file as the allocator, so the linker cannot redirect it - the entry is rewritten at run time,
// before ESP-Hosted starts. The entry is looked up by its address, so it does not depend on the structure of the table.
extern "C" {
void* hosted_malloc_align(size_t size, size_t align);
extern char g_hosted_osi_funcs;        // only its address is needed
}
static void* malloc_align_psram(size_t size, size_t align) {
    if (align < 128) align = 128;              // the cache line of the P4's PSRAM is 128 bytes
    size_t sz = (size + 127) & ~(size_t)127;
    void* p = heap_caps_aligned_alloc(align, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_aligned_alloc(align, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_aligned_alloc(align, sz, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    return p;                                                      // the library frees it with free(): good for all of them
}
int hosted_mem_setup() {
    void** t = reinterpret_cast<void**>(&g_hosted_osi_funcs);
    int n = 0;
    for (int i = 0; i < 0xF4 / (int)sizeof(void*); i++)
        if (t[i] == reinterpret_cast<void*>(&hosted_malloc_align)) { t[i] = reinterpret_cast<void*>(&malloc_align_psram); n++; }
    return n;
}

// ── SDIO bridge buffer ──────────────────────────────────────────────────────
// In block mode the SDIO driver accepts a buffer only if both its address AND its length are multiples of the cache line
// (PSRAM: 128 bytes on the P4);
// otherwise ESP_ERR_INVALID_ARG ("sdio_write_task: Failed to send data: 258 ... Unrecoverable host sdio state" -> restart).
// The length of Wi-Fi packets is arbitrary (e.g. 1502), so buffers in PSRAM are taken out / in through a small
// internal DMA buffer. With a buffer in internal RAM (and an aligned one in PSRAM) the driver works unchanged.
#include <esp_memory_utils.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>
#include <sdmmc_cmd.h>

extern "C" {
esp_err_t __real_sdmmc_io_read_bytes(sdmmc_card_t*, uint32_t, uint32_t, void*, size_t);
esp_err_t __real_sdmmc_io_write_bytes(sdmmc_card_t*, uint32_t, uint32_t, const void*, size_t);
esp_err_t __real_sdmmc_io_read_blocks(sdmmc_card_t*, uint32_t, uint32_t, void*, size_t);
esp_err_t __real_sdmmc_io_write_blocks(sdmmc_card_t*, uint32_t, uint32_t, const void*, size_t);
}

namespace {
constexpr size_t BOUNCE = 2048;                       // 4 blocks of 512 (a Wi-Fi packet is at most 1600 bytes); a longer one goes in pieces
struct Bounce { uint8_t* buf = nullptr; SemaphoreHandle_t mx = nullptr; };
Bounce g_rd, g_wr;

// Exactly the driver's own condition (sdmmc_host_check_buffer_alignment): both the address and the length must be multiples
// of the cache line - for PSRAM on the P4 that is the L2 line (128 bytes), for internal RAM the 64-byte L1 line.
bool needs_bounce(sdmmc_card_t* c, const void* p, size_t n) {
    if (c && c->host.check_buffer_alignment) return !c->host.check_buffer_alignment(c->host.slot, p, n);
    return esp_ptr_external_ram(p) && ((((uintptr_t)p) & 127) || (n & 127));
}
bool bounce_get(Bounce& b) {
    if (!b.mx) { static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED; SemaphoreHandle_t m = xSemaphoreCreateMutex();
                 portENTER_CRITICAL(&mux); if (!b.mx) { b.mx = m; m = nullptr; } portEXIT_CRITICAL(&mux); if (m) vSemaphoreDelete(m); }
    xSemaphoreTake(b.mx, portMAX_DELAY);
    if (!b.buf) { xSemaphoreGive(b.mx); return false; }       // allocated at start-up (hosted_bounce_setup); later there is no DMA RAM left for it
    return true;
}
template <class F> esp_err_t rd(F real, sdmmc_card_t* c, uint32_t fn, uint32_t addr, void* dst, size_t n, size_t step) {
    if (!needs_bounce(c, dst, n)) return real(c, fn, addr, dst, n);
    if (!bounce_get(g_rd)) return ESP_ERR_NO_MEM;
    esp_err_t r = ESP_OK; uint8_t* d = (uint8_t*)dst;
    while (n && r == ESP_OK) {
        size_t k = n > step ? step : n;
        r = real(c, fn, addr, g_rd.buf, k);
        if (r == ESP_OK) { memcpy(d, g_rd.buf, k); d += k; addr += k; n -= k; }
    }
    xSemaphoreGive(g_rd.mx); return r;
}
template <class F> esp_err_t wr(F real, sdmmc_card_t* c, uint32_t fn, uint32_t addr, const void* src, size_t n, size_t step) {
    if (!needs_bounce(c, src, n)) return real(c, fn, addr, src, n);
    if (!bounce_get(g_wr)) return ESP_ERR_NO_MEM;
    esp_err_t r = ESP_OK; const uint8_t* s = (const uint8_t*)src;
    while (n && r == ESP_OK) {
        size_t k = n > step ? step : n;
        memcpy(g_wr.buf, s, k);
        r = real(c, fn, addr, g_wr.buf, k);
        if (r == ESP_OK) { s += k; addr += k; n -= k; }
    }
    xSemaphoreGive(g_wr.mx); return r;
}
}

// The splitting is at block boundaries (512), with increasing address - exactly as ESP-Hosted itself slices it.
extern "C" {
// Byte mode (<= 512 bytes): the driver itself copies an unaligned buffer into its own aligned buffer if the card
// was initialised that way; if it still rejects it (ESP_ERR_INVALID_ARG), we try again through the bridge.
esp_err_t __wrap_sdmmc_io_read_bytes(sdmmc_card_t* c, uint32_t fn, uint32_t addr, void* dst, size_t n) {
    esp_err_t r = __real_sdmmc_io_read_bytes(c, fn, addr, dst, n);
    if (r == ESP_ERR_INVALID_ARG && n <= BOUNCE && bounce_get(g_rd)) {
        r = __real_sdmmc_io_read_bytes(c, fn, addr, g_rd.buf, n); if (r == ESP_OK) memcpy(dst, g_rd.buf, n); xSemaphoreGive(g_rd.mx); }
    return r; }
esp_err_t __wrap_sdmmc_io_write_bytes(sdmmc_card_t* c, uint32_t fn, uint32_t addr, const void* src, size_t n) {
    esp_err_t r = __real_sdmmc_io_write_bytes(c, fn, addr, src, n);
    if (r == ESP_ERR_INVALID_ARG && n <= BOUNCE && bounce_get(g_wr)) {
        memcpy(g_wr.buf, src, n); r = __real_sdmmc_io_write_bytes(c, fn, addr, g_wr.buf, n); xSemaphoreGive(g_wr.mx); }
    return r; }
esp_err_t __wrap_sdmmc_io_read_blocks(sdmmc_card_t* c, uint32_t fn, uint32_t addr, void* dst, size_t n) {
    return rd(__real_sdmmc_io_read_blocks, c, fn, addr, dst, n, BOUNCE); }
esp_err_t __wrap_sdmmc_io_write_blocks(sdmmc_card_t* c, uint32_t fn, uint32_t addr, const void* src, size_t n) {
    return wr(__real_sdmmc_io_write_blocks, c, fn, addr, src, n, BOUNCE); }
}

// ── SD card bridge buffer ─────────────────────────────────────────────────
// The buffers of the FAT layer (above the 512-byte allocation limit) are in PSRAM; if the address/length is not aligned to the
// cache line, the SD driver would request an internal bridge per sector with heap_caps_malloc(512, MALLOC_CAP_DMA).
// With Wi-Fi on there is no such RAM left ("sdmmc_read_sectors: not enough mem", and "flash write failed"
// when saving). So it is taken through a 4 KB (8-sector) bridge allocated at start-up.
extern "C" {
esp_err_t __real_sdmmc_read_sectors(sdmmc_card_t*, void*, size_t, size_t);
esp_err_t __real_sdmmc_write_sectors(sdmmc_card_t*, const void*, size_t, size_t);
}
namespace {
constexpr size_t SD_BOUNCE = 4096;
Bounce g_sd;
bool sd_aligned(sdmmc_card_t* c, const void* p, size_t n) {
    return c && c->host.check_buffer_alignment && c->host.check_buffer_alignment(c->host.slot, p, n);
}
}
extern "C" esp_err_t __wrap_sdmmc_read_sectors(sdmmc_card_t* c, void* dst, size_t start, size_t count) {
    const size_t bs = c ? c->csd.sector_size : 512;
    if (!count || !bs || bs > SD_BOUNCE || sd_aligned(c, dst, bs * count) || !g_sd.buf) return __real_sdmmc_read_sectors(c, dst, start, count);
    xSemaphoreTake(g_sd.mx, portMAX_DELAY);
    esp_err_t r = ESP_OK; uint8_t* d = (uint8_t*)dst; const size_t per = SD_BOUNCE / bs;
    while (count && r == ESP_OK) {
        size_t k = count > per ? per : count;
        r = __real_sdmmc_read_sectors(c, g_sd.buf, start, k);
        if (r == ESP_OK) { memcpy(d, g_sd.buf, k * bs); d += k * bs; start += k; count -= k; }
    }
    xSemaphoreGive(g_sd.mx); return r;
}
extern "C" esp_err_t __wrap_sdmmc_write_sectors(sdmmc_card_t* c, const void* src, size_t start, size_t count) {
    const size_t bs = c ? c->csd.sector_size : 512;
    if (!count || !bs || bs > SD_BOUNCE || sd_aligned(c, src, bs * count) || !g_sd.buf) return __real_sdmmc_write_sectors(c, src, start, count);
    xSemaphoreTake(g_sd.mx, portMAX_DELAY);
    esp_err_t r = ESP_OK; const uint8_t* s = (const uint8_t*)src; const size_t per = SD_BOUNCE / bs;
    while (count && r == ESP_OK) {
        size_t k = count > per ? per : count;
        memcpy(g_sd.buf, s, k * bs);
        r = __real_sdmmc_write_sectors(c, g_sd.buf, start, k);
        if (r == ESP_OK) { s += k * bs; start += k; count -= k; }
    }
    xSemaphoreGive(g_sd.mx); return r;
}

// To be called at start-up: the two bridge buffers (2 x 2 KB of DMA-capable internal RAM) and the locks are allocated NOW - after
// Wi-Fi has started the DMA-capable internal RAM runs out (~1 KB is left according to the log), and we would not get any then.
int hosted_bounce_setup() {
    int ok = 0;
    Bounce* all[2] = { &g_rd, &g_wr };
    for (Bounce* b : all) {
        if (!b->mx) b->mx = xSemaphoreCreateMutex();
        if (!b->buf) b->buf = (uint8_t*)heap_caps_aligned_alloc(128, BOUNCE, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
        ok += b->buf && b->mx;
    }
    if (!g_sd.mx) g_sd.mx = xSemaphoreCreateMutex();
    if (!g_sd.buf) g_sd.buf = (uint8_t*)heap_caps_aligned_alloc(128, SD_BOUNCE, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    ok += g_sd.buf && g_sd.mx;
    return ok;
}

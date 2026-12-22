// Az ESP-Hosted (a C6-tal SDIO-n beszélő Wi-Fi / Bluetooth réteg) DMA-pufferei a PSRAM-ba.
// Az előre fordított Arduino-könyvtárban a CONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM ki van kapcsolva, ezért a
// (20+5) x 1600 bájtos pufferkészletet egy darabban a belső RAM-ból kérné; ha ott nincs ekkora összefüggő blokk,
// a könyvtár assert-tel leáll (folyamatos újraindulás). A P4 SDMMC-je tud PSRAM-ba DMA-zni (128 bájtos igazítással),
// ezért a linker --wrap=transport_util_malloc kapcsolójával ezt a foglalást ide irányítjuk.
#include <esp_heap_caps.h>
#include <stddef.h>

extern "C" {
void* __real_transport_util_malloc(size_t size, int cap);
void* __wrap_transport_util_malloc(size_t size, int cap) {
    if (cap == 1) {                                             // HOSTED_MEM_CAP_DMA
        size_t sz = (size + 127) & ~(size_t)127;                  // teljes cache-sorok: a szinkronizálás nem ér át más adatba
        void* p = heap_caps_aligned_alloc(128, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
        if (!p) p = heap_caps_aligned_alloc(128, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (p) return p;
    }
    return __real_transport_util_malloc(size, cap);
}
}

// A kisebb DMA-pufferek (pl. a C6-nak küldött első konfigurációs üzenet) a könyvtár saját függvénytábláján
// (g_hosted_osi_funcs) keresztül foglalódnak, kizárólag belső DMA-RAM-ból; ha ez nem sikerül: assert. A tábla
// ugyanabban a fájlban van, mint a foglaló, ezért a linker nem tudja átirányítani - futásidőben írjuk át a bejegyzést,
// mielőtt az ESP-Hosted elindul. A bejegyzést a címe alapján keressük, így nem függ a tábla szerkezetétől.
extern "C" {
void* hosted_malloc_align(size_t size, size_t align);
extern char g_hosted_osi_funcs;        // csak a címe kell
}
static void* malloc_align_psram(size_t size, size_t align) {
    if (align < 128) align = 128;              // a P4 PSRAM-gyorsítótár sora 128 bájt
    size_t sz = (size + 127) & ~(size_t)127;
    void* p = heap_caps_aligned_alloc(align, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_aligned_alloc(align, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_aligned_alloc(align, sz, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    return p;                                                      // a könyvtár free()-vel szabadítja: mindegyikre jó
}
int hosted_mem_setup() {
    void** t = reinterpret_cast<void**>(&g_hosted_osi_funcs);
    int n = 0;
    for (int i = 0; i < 0xF4 / (int)sizeof(void*); i++)
        if (t[i] == reinterpret_cast<void*>(&hosted_malloc_align)) { t[i] = reinterpret_cast<void*>(&malloc_align_psram); n++; }
    return n;
}

// ── SDIO átjáró-puffer ──────────────────────────────────────────────────────
// Az SDIO-meghajtó blokk-módban csak akkor fogad el puffert, ha a címe ÉS a hossza is a gyorsítótár-sor többszöröse
// (PSRAM: 128 bájt a P4-en);
// különben ESP_ERR_INVALID_ARG ("sdio_write_task: Failed to send data: 258 ... Unrecoverable host sdio state" -> újraindulás).
// A Wi-Fi-csomagok hossza tetszőleges (pl. 1502), ezért a PSRAM-os puffereket egy kis belső DMA-pufferen át
// visszük ki / be. Belső RAM-os puffernél (és igazított PSRAM-osnál) változatlanul a meghajtó dolgozik.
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
constexpr size_t BOUNCE = 2048;                       // 4 x 512-es blokk (egy Wi-Fi-csomag legfeljebb 1600 bájt); a hosszabb darabolva megy
struct Bounce { uint8_t* buf = nullptr; SemaphoreHandle_t mx = nullptr; };
Bounce g_rd, g_wr;

// Pontosan a meghajtó saját feltétele (sdmmc_host_check_buffer_alignment): a cím és a hossz is a gyorsítótár-sor
// többszöröse legyen - PSRAM-nál ez a P4-en az L2-sor (128 bájt), belső RAM-nál a 64 bájtos L1-sor.
bool needs_bounce(sdmmc_card_t* c, const void* p, size_t n) {
    if (c && c->host.check_buffer_alignment) return !c->host.check_buffer_alignment(c->host.slot, p, n);
    return esp_ptr_external_ram(p) && ((((uintptr_t)p) & 127) || (n & 127));
}
bool bounce_get(Bounce& b) {
    if (!b.mx) { static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED; SemaphoreHandle_t m = xSemaphoreCreateMutex();
                 portENTER_CRITICAL(&mux); if (!b.mx) { b.mx = m; m = nullptr; } portEXIT_CRITICAL(&mux); if (m) vSemaphoreDelete(m); }
    xSemaphoreTake(b.mx, portMAX_DELAY);
    if (!b.buf) { xSemaphoreGive(b.mx); return false; }       // induláskor foglaltuk (hosted_bounce_setup); később már nincs rá DMA-RAM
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

// A darabolás blokkhatáron (512) történik, növekvő címmel - pontosan úgy, ahogy az ESP-Hosted maga is szeleteli.
extern "C" {
// Bájt-mód (<= 512 bájt): a meghajtó az igazítatlan puffert maga másolja a saját igazított pufferébe, ha a kártya
// így lett inicializálva; ha mégis visszautasítaná (ESP_ERR_INVALID_ARG), az átjárón át próbáljuk újra.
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

// ── SD-kártya átjáró-puffer ─────────────────────────────────────────────────
// A FAT-réteg pufferei (a 512 bájtos foglalási határ fölött) a PSRAM-ban vannak; ha a cím/hossz nincs a
// gyorsítótár-sorhoz igazítva, az SD-meghajtó szektoronként heap_caps_malloc(512, MALLOC_CAP_DMA)-val kérne belső
// átjárót. Bekapcsolt Wi-Fi mellett ilyen RAM nem marad ("sdmmc_read_sectors: not enough mem", mentéskor
// "flash write failed"). Ezért egy induláskor lefoglalt 4 KB-os (8 szektoros) átjárón visszük át.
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

// Induláskor hívandó: a két átjáró-puffer (2 x 2 KB DMA-képes belső RAM) és a zárak MOST foglalódnak le - a Wi-Fi
// elindulása után a DMA-képes belső RAM elfogy (a napló szerint ~1 KB marad), és akkor már nem kapnánk.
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

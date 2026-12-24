// ═══════════════════════════════════════════════════════════════════════════════
//  HAL of the engine on the ESP32-P4 (see engine/hal.h)
//
//  CRSF:   UART1, PIN_CRSF_TX / PIN_CRSF_RX. The UART inverts the polarity itself (uart_set_line_inverse),
//          in half duplex the output driver of the TX pin is switched on only while transmitting, in one-pin mode
//          the GPIO matrix takes the UART RX signal from the TX pin too (so our own echo is seen, as on the RP2040).
//  AUX:    UART2, PIN_AUX_RX (SBUS: 100000 8E2 inverted; CRSF aux and Pot/Btn: 8N1).
//  PPM out: RMT (1 µs resolution).   PPM in: MCPWM capture. The edges are timed by hardware in both.
//  Watchdog: ESP-IDF task watchdog on the engine's task. Reboot guard: __NOINIT_ATTR words.
// ═══════════════════════════════════════════════════════════════════════════════
#include "log.h"
#include <Arduino.h>
#include <LittleFS.h>
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_private/gpio.h"      // gpio_func_sel
#include "driver/mcpwm_cap.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "soc/soc_caps.h"
#include "freertos/semphr.h"
#include "esp_rom_gpio.h"
#include "soc/uart_periph.h"
#include "esp_task_wdt.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_attr.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_rom_sys.h"
#include "i2c_bus.h"
#include <sys/stat.h>
#include <dirent.h>
#include <stdio.h>
#include "../engine/hal.h"
#include "../engine/config.h"
#include "../engine/storage.h"
#include "esp_heap_caps.h"

// ── CRSF UART ────────────────────────────────────────────────────────────────────
namespace {
inline int uartSig(uart_port_t u, int idx) { return uart_periph_signal[u].pins[idx].signal; }

class CrsfPortEsp : public CrsfPort {
public:
    void begin(uint32_t baud, bool single_pin) override {
        if (_inst) uart_driver_delete(_u);
        _single = single_pin;
        uart_config_t c = {};
        c.baud_rate = (int)baud; c.data_bits = UART_DATA_8_BITS; c.parity = UART_PARITY_DISABLE;
        c.stop_bits = UART_STOP_BITS_1; c.flow_ctrl = UART_HW_FLOWCTRL_DISABLE; c.source_clk = UART_SCLK_DEFAULT;
        // 4 kB receive ring: long answers (DEVICE_INFO, parameter chunks) should not be truncated either
        uart_driver_install(_u, 4096, 0, 0, nullptr, 0);
        uart_param_config(_u, &c);
        uart_set_pin(_u, PIN_CRSF_TX, _single ? UART_PIN_NO_CHANGE : PIN_CRSF_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        // If the pin is the UART's own (IOMUX) pin - IO17 / IO18 on the S3 is - uart_set_pin connects it directly, and from then on
        // the UART drives the output: driveTx() could not release the wire. So both pins go through the GPIO matrix.
        gpio_func_sel((gpio_num_t)PIN_CRSF_TX, PIN_FUNC_GPIO);
        esp_rom_gpio_connect_out_signal(PIN_CRSF_TX, uartSig(_u, SOC_UART_TX_PIN_IDX), false, false);
        if (!_single) {
            gpio_func_sel((gpio_num_t)PIN_CRSF_RX, PIN_FUNC_GPIO);
            gpio_input_enable((gpio_num_t)PIN_CRSF_RX);
            esp_rom_gpio_connect_in_signal(PIN_CRSF_RX, uartSig(_u, SOC_UART_RX_PIN_IDX), false);
        }
        if (_single) {
            gpio_input_enable((gpio_num_t)PIN_CRSF_TX);
            esp_rom_gpio_connect_in_signal(PIN_CRSF_TX, uartSig(_u, SOC_UART_RX_PIN_IDX), false);
        }
        // Low latency in reception: swallowing our own echo (crsf.cpp) expects the bytes within ~600 µs.
        uart_set_rx_full_threshold(_u, 8);
        uart_set_rx_timeout(_u, 2);
        _inst = true;
        applyInv();
    }
    void setInvert(bool tx, bool rx) override { _txi = tx; _rxi = rx; applyInv(); }
    void driveTx(bool drive, bool idle_low) override {
        gpio_num_t p = (gpio_num_t)PIN_CRSF_TX;
        if (drive) {
            // gpio_set_direction() connects the plain GPIO output to the pin for a moment: if that is not at the idle level, a spike
            // gets in front of the frame, which the module (and our own echo) reads as an extra byte.
            gpio_set_level(p, idle_low ? 0 : 1);
            gpio_set_pull_mode(p, GPIO_FLOATING);
            gpio_set_direction(p, _single ? GPIO_MODE_INPUT_OUTPUT : GPIO_MODE_OUTPUT);
            // gpio_set_direction connects the plain GPIO output to the pin: UART TX has to be connected back
            esp_rom_gpio_connect_out_signal(PIN_CRSF_TX, uartSig(_u, SOC_UART_TX_PIN_IDX), false, false);
        } else {
            gpio_set_direction(p, GPIO_MODE_INPUT);                       // output driver off, the input stays
            gpio_set_pull_mode(p, idle_low ? GPIO_PULLDOWN_ONLY : GPIO_PULLUP_ONLY);
            if (_single) esp_rom_gpio_connect_in_signal(PIN_CRSF_TX, uartSig(_u, SOC_UART_RX_PIN_IDX), false);
        }
    }
    size_t write(const uint8_t* d, size_t n) override { if (!_inst) return 0; int w = uart_write_bytes(_u, (const char*)d, n); return w < 0 ? 0 : (size_t)w; }
    void   flush() override { if (_inst) uart_wait_tx_done(_u, pdMS_TO_TICKS(10)); }
    int    available() override { size_t n = 0; if (_inst) uart_get_buffered_data_len(_u, &n); return (int)n; }
    int    read() override { uint8_t b; if (_inst && uart_read_bytes(_u, &b, 1, 0) == 1) return b; return -1; }
private:
    uart_port_t _u = UART_NUM_1;
    bool _inst = false, _single = false, _txi = false, _rxi = false;
    void applyInv() {
        if (!_inst) return;
        uart_set_line_inverse(_u, (_txi ? UART_SIGNAL_TXD_INV : 0) | (_rxi ? UART_SIGNAL_RXD_INV : 0));
        // The separate RX pin is held at its idle level: left floating with nothing connected, it picks up our own frames from the TX pin next to it.
        if (!_single) gpio_set_pull_mode((gpio_num_t)PIN_CRSF_RX, _rxi ? GPIO_PULLDOWN_ONLY : GPIO_PULLUP_ONLY);
    }
};

class AuxPortEsp : public AuxPort {
public:
    void begin(uint32_t baud, AuxFormat fmt) override {
        end();
        uart_config_t c = {};
        c.baud_rate = (int)baud; c.data_bits = UART_DATA_8_BITS; c.flow_ctrl = UART_HW_FLOWCTRL_DISABLE; c.source_clk = UART_SCLK_DEFAULT;
        bool sbus = fmt == AuxFormat::SBUS_8E2_INV;
        c.parity = sbus ? UART_PARITY_EVEN : UART_PARITY_DISABLE;
        c.stop_bits = sbus ? UART_STOP_BITS_2 : UART_STOP_BITS_1;
        uart_driver_install(_u, 1024, 0, 0, nullptr, 0);
        uart_param_config(_u, &c);
        const int rx = fmt == AuxFormat::IOX_8N1 ? PIN_IOX_RX : PIN_AUX_RX;
        uart_set_pin(_u, UART_PIN_NO_CHANGE, rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        if (sbus) uart_set_line_inverse(_u, UART_SIGNAL_RXD_INV);
        gpio_set_pull_mode((gpio_num_t)rx, sbus ? GPIO_PULLDOWN_ONLY : GPIO_PULLUP_ONLY);   // an open input should stay at the idle level (SBUS: low)
        uart_set_rx_timeout(_u, 3);
        _inst = true;
    }
    void end() override { if (_inst) { uart_driver_delete(_u); _inst = false; } }
    int available() override { size_t n = 0; if (_inst) uart_get_buffered_data_len(_u, &n); return (int)n; }
    int read() override { uint8_t b; if (_inst && uart_read_bytes(_u, &b, 1, 0) == 1) return b; return -1; }
private:
    uart_port_t _u = UART_NUM_2;
    bool _inst = false;
};

// The RP2040 I/O expander on the receiver of the log's UART0 (BOARD_IOX_UART0). The driver is installed by Log.begin(); here we call
// the IDF directly, because the shared lock of Serial0 would hold up the engine while a log line is written. The speed is common: IOX_BAUD = the log's.
class IoxUart0 : public AuxPort {
public:
    void begin(uint32_t, AuxFormat) override { gpio_set_pull_mode((gpio_num_t)PIN_IOX_RX, GPIO_PULLUP_ONLY); uart_set_rx_timeout(UART_NUM_0, 3); uart_flush_input(UART_NUM_0); }
    void end() override {}
    int available() override { size_t n = 0; uart_get_buffered_data_len(UART_NUM_0, &n); return (int)n; }
    int read() override { uint8_t b; return uart_read_bytes(UART_NUM_0, &b, 1, 0) == 1 ? b : -1; }
};

CrsfPortEsp g_crsf_port;
IoxUart0    g_iox_uart0;
AuxPortEsp  g_aux_port;
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

__NOINIT_ATTR uint32_t g_noinit[4];
} // namespace

CrsfPort& hal_crsf_port() { return g_crsf_port; }
AuxPort&  hal_aux_port()  { return g_aux_port; }
AuxPort&  hal_iox_port()  { if (BOARD_IOX_UART0) return g_iox_uart0; return g_aux_port; }

// ── PPM input: the MCPWM timer records the edges, the latency of the interrupt does not matter ──
static void (*g_ppm_edge)(uint32_t) = nullptr;
static uint32_t g_cap_hz = 80000000;
static bool ppm_captured(mcpwm_cap_channel_handle_t, const mcpwm_capture_event_data_t* e, void*) {
    static uint32_t prev = 0;
    const uint32_t d = e->cap_value - prev; prev = e->cap_value;
    if (g_ppm_edge) g_ppm_edge((uint32_t)(((uint64_t)d * 1000000 + g_cap_hz / 2) / g_cap_hz));
    return false;
}
void hal_ppm_in_begin(int pin, void (*edge)(uint32_t)) {
    static mcpwm_cap_timer_handle_t t = nullptr; static mcpwm_cap_channel_handle_t ch = nullptr;
    g_ppm_edge = edge;
    if (ch) return;
    gpio_set_pull_mode((gpio_num_t)pin, GPIO_PULLUP_ONLY);
    mcpwm_capture_timer_config_t tc = {}; tc.group_id = 0; tc.clk_src = MCPWM_CAPTURE_CLK_SRC_DEFAULT;
    if (mcpwm_new_capture_timer(&tc, &t) != ESP_OK) { Log.println("ppm in: no capture timer"); return; }
    mcpwm_capture_timer_get_resolution(t, &g_cap_hz);
    mcpwm_capture_channel_config_t cc = {}; cc.gpio_num = pin; cc.prescale = 1; cc.flags.pos_edge = 1;
    if (mcpwm_new_capture_channel(t, &cc, &ch) != ESP_OK) { Log.println("ppm in: no capture channel"); return; }
    gpio_set_pull_mode((gpio_num_t)pin, GPIO_PULLUP_ONLY);
    mcpwm_capture_event_callbacks_t cb = {}; cb.on_cap = ppm_captured;
    mcpwm_capture_channel_register_event_callbacks(ch, &cb, nullptr);
    mcpwm_capture_channel_enable(ch); mcpwm_capture_timer_enable(t); mcpwm_capture_timer_start(t);
}

// ── PPM output: the RMT sends the frame; the task only prepares the next one (the changeover of a few tens of µs falls into the sync gap) ──
namespace {
struct PpmOut { rmt_channel_handle_t ch; rmt_encoder_handle_t enc; int (*frame)(void*, uint32_t*); void* arg; volatile bool run; TaskHandle_t task; SemaphoreHandle_t done; } g_ppm = {};
void ppm_task(void*) {
    uint32_t us[PPM_FRAME_SEGS]; rmt_symbol_word_t sym[PPM_FRAME_SEGS / 2 + 4];
    rmt_transmit_config_t tx = {};
    while (g_ppm.run) {
        const int n = g_ppm.frame(g_ppm.arg, us);
        if (n <= 0) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
        uint16_t half[2 * (PPM_FRAME_SEGS / 2 + 4)]; bool lev[2 * (PPM_FRAME_SEGS / 2 + 4)]; int h = 0;
        for (int i = 0; i < n; i++) {
            uint32_t d = us[i];
            while (d > 30000) { half[h] = 20000; lev[h++] = !(i & 1); d -= 20000; }       // one section is at most 32767 µs
            half[h] = (uint16_t)d; lev[h++] = !(i & 1);
        }
        if (h & 1) { half[h] = 1000; lev[h] = lev[h - 1]; half[h - 1] -= 1000; h++; }        // the sync gap cut in two
        for (int i = 0; i < h; i += 2) { sym[i / 2].duration0 = half[i]; sym[i / 2].level0 = lev[i]; sym[i / 2].duration1 = half[i + 1]; sym[i / 2].level1 = lev[i + 1]; }
        if (rmt_transmit(g_ppm.ch, g_ppm.enc, sym, (h / 2) * sizeof sym[0], &tx) != ESP_OK) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
        rmt_tx_wait_all_done(g_ppm.ch, 200);
    }
    xSemaphoreGive(g_ppm.done);
    vTaskDelete(nullptr);
}
}
void hal_ppm_out_begin(int pin, bool invert, int (*frame)(void*, uint32_t*), void* arg) {
    hal_ppm_out_end();
    rmt_tx_channel_config_t c = {};
    c.gpio_num = (gpio_num_t)pin; c.clk_src = RMT_CLK_SRC_DEFAULT; c.resolution_hz = 1000000;
    c.mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL; c.trans_queue_depth = 1; c.flags.invert_out = invert;
    rmt_copy_encoder_config_t ec = {};
    if (rmt_new_tx_channel(&c, &g_ppm.ch) != ESP_OK || rmt_new_copy_encoder(&ec, &g_ppm.enc) != ESP_OK || rmt_enable(g_ppm.ch) != ESP_OK) { Log.println("ppm out: RMT failed"); return; }
    g_ppm.frame = frame; g_ppm.arg = arg;
    if (!g_ppm.done) g_ppm.done = xSemaphoreCreateBinary();
    g_ppm.run = true;
    if (xTaskCreatePinnedToCore(ppm_task, "ppm", 3072, nullptr, 6, &g_ppm.task, 1) != pdPASS) { g_ppm.run = false; g_ppm.task = nullptr; Log.println("ppm out: no task"); }
}
void hal_ppm_out_end() {
    if (g_ppm.task) { g_ppm.run = false; xSemaphoreTake(g_ppm.done, pdMS_TO_TICKS(300)); g_ppm.task = nullptr; }
    if (g_ppm.ch) { rmt_disable(g_ppm.ch); rmt_del_channel(g_ppm.ch); g_ppm.ch = nullptr; }
    if (g_ppm.enc) { rmt_del_encoder(g_ppm.enc); g_ppm.enc = nullptr; }
}

void IRAM_ATTR hal_crit_enter()     { portENTER_CRITICAL(&g_mux); }
void IRAM_ATTR hal_crit_exit()      { portEXIT_CRITICAL(&g_mux); }
void IRAM_ATTR hal_crit_enter_isr() { portENTER_CRITICAL_ISR(&g_mux); }
void IRAM_ATTR hal_crit_exit_isr()  { portEXIT_CRITICAL_ISR(&g_mux); }

void hal_led(uint8_t r, uint8_t g, uint8_t b) {
#if PIN_LED >= 0
    rgbLedWrite(PIN_LED, r, g, b);
#else
    (void)r; (void)g; (void)b;
#endif
}

void hal_wdt_begin(uint32_t timeout_ms) {
    esp_task_wdt_config_t c = {};
    c.timeout_ms = timeout_ms; c.idle_core_mask = 1; c.trigger_panic = true;   // the idle monitoring of core 0 stays (Arduino default)   // panic = restart, seen by the crash counter
    esp_task_wdt_reconfigure(&c);
    esp_task_wdt_add(nullptr);
}
void     hal_wdt_feed()   { esp_task_wdt_reset(); }
uint32_t hal_random32()   { return esp_random(); }
void     hal_reboot()     { hal_fs_save_wait(); delay(50); esp_restart(); }

HalBootInfo hal_boot_info() {
    esp_reset_reason_t r = esp_reset_reason();
    HalBootInfo i;
    i.crashed = (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT);
    static bool cleared = false;
    if (!cleared) { cleared = true; if (r == ESP_RST_POWERON || r == ESP_RST_BROWNOUT) { g_noinit[0] = g_noinit[1] = g_noinit[2] = g_noinit[3] = 0; } }
    return i;
}
bool hal_boot_button() {
    if (BOARD_BOOT_PIN < 0) return false;
    pinMode(BOARD_BOOT_PIN, INPUT_PULLUP); delayMicroseconds(50);
    return digitalRead(BOARD_BOOT_PIN) == LOW;
}
uint32_t* hal_noinit_words() { hal_boot_info(); return g_noinit; }

// ── Storage: SD card (/sdcard/anytx) if there is one; otherwise the LittleFS partition of the internal flash ──
// main.cpp mounts the SD card BEFORE starting the engine (hal_fs_set_sd). On the card the settings and the
// models (profiles) can be backed up/copied on a computer too. If there is no AnyTx data on the card yet but there is
// on the internal flash, it is copied over once at the first start (the internal copy stays as a backup).
static bool g_sd_ok = false;
static const char* g_root = "/littlefs";
void hal_fs_set_sd(bool present) { g_sd_ok = present; }
const char* hal_fs_root() { return g_root; }
// Background writing: a low-priority task on core 0. One request at a time; the copy is in PSRAM.
// (Without an SD card, writing the internal flash still stops both cores because of the cache, only in shorter pieces.)
namespace {
struct SaveJob { char rel[32], tmp[32]; uint8_t* buf; size_t cap, n; };
SaveJob           g_job = {};
volatile bool     g_job_busy = false;
TaskHandle_t      g_job_task = nullptr;
// File operation on behalf of the engine (hal_fs_run): the engine waits for it but runs pump() meanwhile.
void            (*g_pump)() = nullptr;
TaskHandle_t      g_pump_task = nullptr;
void (* volatile  g_call)(void*) = nullptr;
void*             g_call_arg = nullptr;
bool              g_in_call = false;                       // written only by the engine's task
const UBaseType_t SAVE_PRIO = 1, CALL_PRIO = 3;            // an operation the engine is waiting for goes ahead of drawing too
void save_task(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (auto fn = g_call) {
            __sync_synchronize();
            fn(g_call_arg);
            __sync_synchronize();
            g_call = nullptr;
            xTaskNotifyGive(g_pump_task);
            vTaskPrioritySet(nullptr, SAVE_PRIO);
            if (g_call) vTaskPrioritySet(nullptr, CALL_PRIO);  // the next one has already arrived meanwhile
        }
        if (!g_job_busy) continue;
        const uint32_t t0 = millis();
        const bool ok = fsWriteFile(g_job.rel, g_job.tmp, g_job.buf, g_job.n);
        Log.printf("settings: %s in %u ms (background, stack left %u)\n", ok ? "saved" : "SAVE FAILED", (unsigned)(millis() - t0), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
        g_job_busy = false;
    }
}
}
static bool save_task_ready();
int hal_fs_save_async(const char* rel, const char* tmp_rel, const void* data, size_t n) {
    if (g_job_busy) return 0;
    if (n > g_job.cap) {
        uint8_t* b = (uint8_t*)heap_caps_realloc(g_job.buf, n, MALLOC_CAP_SPIRAM);
        if (!b) return -1;
        g_job.buf = b; g_job.cap = n;
    }
    if (!save_task_ready()) return -1;
    snprintf(g_job.rel, sizeof g_job.rel, "%s", rel); snprintf(g_job.tmp, sizeof g_job.tmp, "%s", tmp_rel);
    memcpy(g_job.buf, data, n); g_job.n = n;
    g_job_busy = true;
    xTaskNotifyGive(g_job_task);
    return 1;
}
static bool save_task_ready() {
    if (!g_job_task && xTaskCreatePinnedToCore(save_task, "save", 5120, nullptr, SAVE_PRIO, &g_job_task, 0) != pdPASS) g_job_task = nullptr;
    return g_job_task != nullptr;
}
static bool can_pump() { return g_pump && !g_in_call && xTaskGetCurrentTaskHandle() == g_pump_task; }
static void pump_once() { g_in_call = true; g_pump(); g_in_call = false; ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2)); }
void hal_fs_set_pump(void (*pump)()) { g_pump_task = xTaskGetCurrentTaskHandle(); g_pump = pump; }
void hal_fs_run(void (*fn)(void*), void* arg) {
    if (!can_pump() || !save_task_ready()) { fn(arg); return; }
    g_call_arg = arg; __sync_synchronize(); g_call = fn;
    vTaskPrioritySet(g_job_task, CALL_PRIO);               // hurries a background write in progress too
    xTaskNotifyGive(g_job_task);
    while (g_call) pump_once();
    __sync_synchronize();
}
void hal_fs_save_wait() {
    const uint32_t t0 = millis();
    while (g_job_busy && millis() - t0 < 2000) { if (can_pump()) pump_once(); else vTaskDelay(pdMS_TO_TICKS(1)); }
}
bool hal_fs_on_sd() { return g_root[1] == 's'; }

static void copy_file(const char* from, const char* to) {
    FILE* a = fopen(from, "rb"); if (!a) return;
    FILE* b = fopen(to, "wb"); if (!b) { fclose(a); return; }
    static uint8_t buf[1024]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) fwrite(buf, 1, n, b);
    fclose(a); fclose(b);
}

bool hal_fs_mount() {
    bool lfs = LittleFS.begin(true, "/littlefs", 10, "spiffs");     // partition labelled "spiffs", formatted on first use
    if (g_sd_ok) {
        mkdir("/sdcard/anytx", 0777);
        struct stat st;
        if (stat("/sdcard/anytx", &st) == 0) {
            g_root = "/sdcard/anytx";
            mkdir("/sdcard/anytx/p", 0777);
            if (lfs && stat("/sdcard/anytx/settings.bin", &st) != 0 && stat("/littlefs/settings.bin", &st) == 0) {
                copy_file("/littlefs/settings.bin", "/sdcard/anytx/settings.bin");
                if (DIR* d = opendir("/littlefs/p")) {
                    while (struct dirent* e = readdir(d)) {
                        if (strlen(e->d_name) != 8) continue;
                        char f[64], t[64];
                        snprintf(f, sizeof f, "/littlefs/p/%s", e->d_name); snprintf(t, sizeof t, "/sdcard/anytx/p/%s", e->d_name);
                        copy_file(f, t);
                    }
                    closedir(d);
                }
                Log.println("engine fs: settings and models copied from internal flash to the SD card");
            }
            Log.println("engine fs: settings and models on the SD card (/anytx)");
            return true;
        }
    }
    g_root = "/littlefs";
    Log.printf("engine fs: internal flash %s, %u kB used of %u kB\n", lfs ? "mounted" : "MOUNT FAILED",
                  lfs ? (unsigned)(LittleFS.usedBytes() / 1024) : 0u, lfs ? (unsigned)(LittleFS.totalBytes() / 1024) : 0u);
    return lfs;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Panel I/O: the free pins of JP1 as direct buttons / potentiometers (called by the engine's task, 2 kHz)
//  Analog: ADC oneshot, 12 bit, 12 dB attenuation (0..~3.1 V). IO49-52 are on ADC2; free to use on the P4
//  because Wi-Fi runs on the C6. One read takes a few µs, the 4 axes together stay well below the 0.5 ms loop.
// ═══════════════════════════════════════════════════════════════════════════════
static adc_oneshot_unit_handle_t s_adc[2] = {};
static bool adc_chan(int gpio, adc_unit_t* u, adc_channel_t* c) {
    if (adc_oneshot_io_to_channel(gpio, u, c) != ESP_OK) return false;
    int k = (*u == ADC_UNIT_1) ? 0 : 1;
    if (!s_adc[k]) {
        adc_oneshot_unit_init_cfg_t uc = {}; uc.unit_id = *u; uc.ulp_mode = ADC_ULP_MODE_DISABLE;
        if (adc_oneshot_new_unit(&uc, &s_adc[k]) != ESP_OK) { s_adc[k] = nullptr; return false; }
    }
    return true;
}
void hal_pio_setup(int gpio, uint8_t func, bool pull_down) {
    if (gpio < 0) return;
    gpio_reset_pin((gpio_num_t)gpio);
    if (func == 2) {                                   // analog: without a pull, with the ADC channel configured
        adc_unit_t u; adc_channel_t c;
        gpio_set_direction((gpio_num_t)gpio, GPIO_MODE_DISABLE);
        gpio_set_pull_mode((gpio_num_t)gpio, GPIO_FLOATING);
        if (adc_chan(gpio, &u, &c)) {
            adc_oneshot_chan_cfg_t cc = {}; cc.atten = ADC_ATTEN_DB_12; cc.bitwidth = ADC_BITWIDTH_12;
            adc_oneshot_config_channel(s_adc[u == ADC_UNIT_1 ? 0 : 1], c, &cc);
        }
        return;
    }
    gpio_set_direction((gpio_num_t)gpio, GPIO_MODE_INPUT);
    if (func == 1) gpio_set_pull_mode((gpio_num_t)gpio, pull_down ? GPIO_PULLDOWN_ONLY : GPIO_PULLUP_ONLY);
    else           gpio_set_pull_mode((gpio_num_t)gpio, GPIO_FLOATING);
}
int hal_pio_read(int gpio, uint8_t func) {
    if (gpio < 0) return -1;
    if (func == 1) return gpio_get_level((gpio_num_t)gpio);
    if (func == 2) {
        adc_unit_t u; adc_channel_t c; int v = 0;
        if (!adc_chan(gpio, &u, &c)) return -1;
        if (adc_oneshot_read(s_adc[u == ADC_UNIT_1 ? 0 : 1], c, &v) != ESP_OK) return -1;
        return v;
    }
    return -1;
}

// ─── ADS1115 on the I2C bus ────────────────────────────────────────────────────
// Its own low-priority task (core 0) measures the enabled channels in turn: single-shot measurement,
// single-ended AINx-GND, ±4.096 V, 860 samples/s (~1.2 ms per channel). The engine reads only the latest
// value (hal_ads_read), so I2C never stops the 2 kHz loop. The address: the first that answers
// of 0x48..0x4B; if the chip disappears, it searches again every 0.5 s.
static volatile uint8_t s_ads_mask = 0, s_ads_addr = 0;
static volatile int16_t s_ads_val[4] = { -1, -1, -1, -1 };
static TaskHandle_t     s_ads_task = nullptr;

static bool ads_w16(i2c_master_dev_handle_t d, uint8_t reg, uint16_t v) { uint8_t b[3] = { reg, (uint8_t)(v >> 8), (uint8_t)v }; return i2c_write(d, b, 3); }
static bool ads_r16(i2c_master_dev_handle_t d, uint8_t reg, uint16_t* v) {
    uint8_t b[2]; if (!i2c_write_read(d, &reg, 1, b, 2)) return false; *v = (uint16_t)((b[0] << 8) | b[1]); return true;
}
static void ads_forget() { for (int k = 0; k < 4; k++) s_ads_val[k] = -1; }

static void ads_task(void*) {
    i2c_master_dev_handle_t dev = nullptr; int ch = -1; uint8_t fails = 0;
    for (;;) {
        uint8_t mask = s_ads_mask & 0x0F;
        if (!mask) {
            if (dev) { i2c_master_bus_rm_device(dev); dev = nullptr; }
            s_ads_addr = 0; ads_forget(); ch = -1; vTaskDelay(pdMS_TO_TICKS(50)); continue;
        }
        if (!dev) {
            uint8_t at = 0;
            for (uint8_t a = 0x48; a <= 0x4B && !at; a++) if (i2c_probe(a)) at = a;
            if (at) dev = i2c_dev(at);
            if (!dev) { s_ads_addr = 1; ads_forget(); vTaskDelay(pdMS_TO_TICKS(500)); continue; }
            s_ads_addr = at; fails = 0; ch = -1;
            Log.printf("ADS1115 found at 0x%02X\n", at);
        }
        int nx = ch; do { nx = (nx + 1) & 3; } while (!((mask >> nx) & 1u));
        // OS=1 (start), MUX=1xx (AINx-GND), PGA=001 (±4.096 V), MODE=1 (single-shot), DR=111 (860/s), comparator off
        uint16_t cfg = (uint16_t)(0x8000u | ((4u + nx) << 12) | (1u << 9) | (1u << 8) | (7u << 5) | 3u), st = 0, raw = 0;
        bool ok = ads_w16(dev, 1, cfg);
        if (ok) {
            vTaskDelay(1);                                       // the measurement takes ~1.16 ms: sleep until then
            for (int t = 0; t < 12; t++) { if (!ads_r16(dev, 1, &st)) { ok = false; break; } if (st & 0x8000u) break; esp_rom_delay_us(100); }
            ok = ok && (st & 0x8000u) && ads_r16(dev, 0, &raw);
        }
        if (ok) {
            int16_t v = (int16_t)raw; s_ads_val[nx] = v < 0 ? 0 : v; fails = 0; ch = nx;
            for (int k = 0; k < 4; k++) if (!((mask >> k) & 1u)) s_ads_val[k] = -1;
        } else if (++fails >= 5) {
            Log.println("ADS1115 lost");
            i2c_master_bus_rm_device(dev); dev = nullptr; s_ads_addr = 1; ads_forget();
            vTaskDelay(pdMS_TO_TICKS(500));
        } else vTaskDelay(1);
    }
}
void hal_ads_config(uint8_t mask) {
    s_ads_mask = mask & 0x0F;
    if (s_ads_mask && !s_ads_task) xTaskCreatePinnedToCore(ads_task, "ads1115", 3072, nullptr, 3, &s_ads_task, 0);
}
int hal_ads_read(uint8_t ch) { return (ch < 4 && ((s_ads_mask >> ch) & 1u)) ? s_ads_val[ch] : -1; }
uint8_t hal_ads_addr() { return s_ads_mask ? (s_ads_addr ? s_ads_addr : 1) : 0; }

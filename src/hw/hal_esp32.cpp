// ═══════════════════════════════════════════════════════════════════════════════
//  A motor HAL-ja az ESP32-P4-en (lásd engine/hal.h)
//
//  CRSF:   UART1, PIN_CRSF_TX / PIN_CRSF_RX. A polaritást az UART maga fordítja (uart_set_line_inverse),
//          félduplexben a TX láb kimeneti meghajtóját csak adás idejére kapcsoljuk be, egylábas módban
//          a GPIO-mátrix az UART RX jelét is a TX lábról veszi (így látszik a saját visszhang, mint az RP2040-en).
//  AUX:    UART2, PIN_AUX_RX (SBUS: 100000 8E2 fordítva; CRSF aux és Pot/Btn: 8N1).
//  PPM ki: gptimer riasztás (1 µs felbontás), az előző riasztáshoz képest ütemezve.
//  PPM be: GPIO felfutó él megszakítás.
//  Watchdog: ESP-IDF task watchdog a motor taszkján. Újraindítás-őr: __NOINIT_ATTR szavak.
// ═══════════════════════════════════════════════════════════════════════════════
#include "log.h"
#include <Arduino.h>
#include <LittleFS.h>
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_private/gpio.h"      // gpio_func_sel
#include "driver/gptimer.h"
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
        // 4 kB vételi gyűrű: a hosszú válaszok (DEVICE_INFO, paraméter-darabok) se csonkuljanak
        uart_driver_install(_u, 4096, 0, 0, nullptr, 0);
        uart_param_config(_u, &c);
        uart_set_pin(_u, PIN_CRSF_TX, _single ? UART_PIN_NO_CHANGE : PIN_CRSF_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        // Ha a láb az UART saját (IOMUX) lába - az S3-on az IO17 / IO18 az -, az uart_set_pin közvetlenül köti be, és a kimenetet
        // onnantól az UART hajtja: a driveTx() nem tudná elengedni a vezetéket. Ezért mindkét láb a GPIO-mátrixon át megy.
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
        // Kis késleltetés a vételben: a saját visszhang elnyelése (crsf.cpp) ~600 µs-on belül várja a bájtokat.
        uart_set_rx_full_threshold(_u, 8);
        uart_set_rx_timeout(_u, 2);
        _inst = true;
        applyInv();
    }
    void setInvert(bool tx, bool rx) override { _txi = tx; _rxi = rx; applyInv(); }
    void driveTx(bool drive, bool idle_low) override {
        gpio_num_t p = (gpio_num_t)PIN_CRSF_TX;
        if (drive) {
            // A gpio_set_direction() egy pillanatra a sima GPIO-kimenetet köti a lábra: ha az nem a nyugalmi szinten áll, a keret
            // elé tüske kerül, amit a modul (és a saját visszhang) egy plusz bájtnak olvas.
            gpio_set_level(p, idle_low ? 0 : 1);
            gpio_set_pull_mode(p, GPIO_FLOATING);
            gpio_set_direction(p, _single ? GPIO_MODE_INPUT_OUTPUT : GPIO_MODE_OUTPUT);
            // a gpio_set_direction a sima GPIO-kimenetet köti a lábra: az UART TX-et vissza kell kötni
            esp_rom_gpio_connect_out_signal(PIN_CRSF_TX, uartSig(_u, SOC_UART_TX_PIN_IDX), false, false);
        } else {
            gpio_set_direction(p, GPIO_MODE_INPUT);                       // kimeneti meghajtó ki, a bemenet marad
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
    void applyInv() { if (_inst) uart_set_line_inverse(_u, (_txi ? UART_SIGNAL_TXD_INV : 0) | (_rxi ? UART_SIGNAL_RXD_INV : 0)); }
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
        else gpio_set_pull_mode((gpio_num_t)rx, GPIO_PULLUP_ONLY);   // nyitott bemenet ne zajongjon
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

// Az RP2040 I/O-bővítő a napló UART0-jának vevőjén (BOARD_IOX_UART0). A meghajtót a Log.begin() telepíti; itt közvetlenül az IDF-et
// hívjuk, mert a Serial0 közös zárja egy naplósor írása alatt feltartaná a motort. A sebesség közös: IOX_BAUD = a naplóé.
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

// ── PPM kimenet: gptimer ─────────────────────────────────────────────────────────
gptimer_handle_t g_ppm_timer = nullptr;
uint32_t (*g_ppm_cb)(void*) = nullptr;
void* g_ppm_arg = nullptr;

bool ppm_alarm(gptimer_handle_t t, const gptimer_alarm_event_data_t* e, void*) {
    uint32_t d = g_ppm_cb ? g_ppm_cb(g_ppm_arg) : 0;
    if (!d) return false;
    gptimer_alarm_config_t a = {};
    a.alarm_count = e->alarm_value + d;              // az előző riasztáshoz képest: nincs csúszás
    gptimer_set_alarm_action(t, &a);
    return false;
}

__NOINIT_ATTR uint32_t g_noinit[4];
} // namespace

CrsfPort& hal_crsf_port() { return g_crsf_port; }
AuxPort&  hal_aux_port()  { return g_aux_port; }
AuxPort&  hal_iox_port()  { if (BOARD_IOX_UART0) return g_iox_uart0; return g_aux_port; }

void hal_ppm_in_begin(int pin, void (*isr)()) {
    pinMode(pin, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(pin), isr, RISING);
}

void hal_ppm_timer_start(uint32_t first_us, uint32_t (*cb)(void*), void* arg) {
    hal_ppm_timer_stop();
    g_ppm_cb = cb; g_ppm_arg = arg;
    gptimer_config_t c = {};
    c.clk_src = GPTIMER_CLK_SRC_DEFAULT; c.direction = GPTIMER_COUNT_UP; c.resolution_hz = 1000000;
    if (gptimer_new_timer(&c, &g_ppm_timer) != ESP_OK) { g_ppm_timer = nullptr; return; }
    gptimer_event_callbacks_t cbs = {}; cbs.on_alarm = ppm_alarm;
    gptimer_register_event_callbacks(g_ppm_timer, &cbs, nullptr);
    gptimer_enable(g_ppm_timer);
    gptimer_alarm_config_t a = {}; a.alarm_count = first_us;
    gptimer_set_alarm_action(g_ppm_timer, &a);
    gptimer_start(g_ppm_timer);
}
void hal_ppm_timer_stop() {
    if (!g_ppm_timer) return;
    gptimer_stop(g_ppm_timer); gptimer_disable(g_ppm_timer); gptimer_del_timer(g_ppm_timer);
    g_ppm_timer = nullptr;
}
void hal_ppm_pin_begin(int pin) { gpio_reset_pin((gpio_num_t)pin); gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT); }
void hal_ppm_pin_write(int pin, bool level) { gpio_set_level((gpio_num_t)pin, level ? 1 : 0); }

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
    c.timeout_ms = timeout_ms; c.idle_core_mask = 1; c.trigger_panic = true;   // a core 0 idle-figyelése marad (Arduino-alapérték)   // pánik = újraindulás, a crash-számláló látja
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

// ── Tárolás: SD-kártya (/sdcard/anytx), ha van; különben a belső flash LittleFS-partíciója ──
// Az SD-t a main.cpp csatolja a motor indítása ELŐTT (hal_fs_set_sd). A kártyán a beállítások és a
// modellek (profilok) számítógépen is menthetők/másolhatók. Ha a kártyán még nincs AnyTx-adat, de a
// belső flash-en van, az első induláskor egyszer átmásoljuk (a belső példány tartalékként megmarad).
static bool g_sd_ok = false;
static const char* g_root = "/littlefs";
void hal_fs_set_sd(bool present) { g_sd_ok = present; }
const char* hal_fs_root() { return g_root; }
// Háttérírás: egy kis prioritású taszk a core 0-n. Egyszerre egy kérés; a másolat a PSRAM-ban.
// (SD nélkül a belső flash írása a gyorsítótár miatt így is megállítja mindkét magot, csak rövidebb darabokban.)
namespace {
struct SaveJob { char rel[32], tmp[32]; uint8_t* buf; size_t cap, n; };
SaveJob           g_job = {};
volatile bool     g_job_busy = false;
TaskHandle_t      g_job_task = nullptr;
void save_task(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (!g_job_busy) continue;
        const uint32_t t0 = millis();
        const bool ok = fsWriteFile(g_job.rel, g_job.tmp, g_job.buf, g_job.n);
        Log.printf("settings: %s in %u ms (background, stack left %u)\n", ok ? "saved" : "SAVE FAILED", (unsigned)(millis() - t0), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
        g_job_busy = false;
    }
}
}
int hal_fs_save_async(const char* rel, const char* tmp_rel, const void* data, size_t n) {
    if (g_job_busy) return 0;
    if (n > g_job.cap) {
        uint8_t* b = (uint8_t*)heap_caps_realloc(g_job.buf, n, MALLOC_CAP_SPIRAM);
        if (!b) return -1;
        g_job.buf = b; g_job.cap = n;
    }
    if (!g_job_task && xTaskCreatePinnedToCore(save_task, "save", 4096, nullptr, 1, &g_job_task, 0) != pdPASS) { g_job_task = nullptr; return -1; }
    snprintf(g_job.rel, sizeof g_job.rel, "%s", rel); snprintf(g_job.tmp, sizeof g_job.tmp, "%s", tmp_rel);
    memcpy(g_job.buf, data, n); g_job.n = n;
    g_job_busy = true;
    xTaskNotifyGive(g_job_task);
    return 1;
}
void hal_fs_save_wait() { for (int i = 0; g_job_busy && i < 2000; i++) vTaskDelay(pdMS_TO_TICKS(1)); }
bool hal_fs_on_sd() { return g_root[1] == 's'; }

static void copy_file(const char* from, const char* to) {
    FILE* a = fopen(from, "rb"); if (!a) return;
    FILE* b = fopen(to, "wb"); if (!b) { fclose(a); return; }
    static uint8_t buf[1024]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) fwrite(buf, 1, n, b);
    fclose(a); fclose(b);
}

bool hal_fs_mount() {
    bool lfs = LittleFS.begin(true, "/littlefs", 10, "spiffs");     // "spiffs" címkéjű partíció, első használatkor formázva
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
//  Panel I/O: a JP1 szabad lábai közvetlen gombként / potméterként (a motor taszkja hívja, 2 kHz)
//  Analóg: ADC oneshot, 12 bit, 12 dB csillapítás (0..~3,1 V). Az IO49-52 az ADC2-n van; a P4-en szabad,
//  mert a Wi-Fi a C6-on fut. Egy olvasás néhány µs, a 4 tengely együtt jóval a 0,5 ms-os ciklus alatt marad.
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
    if (func == 2) {                                   // analóg: húzás nélkül, az ADC-csatorna konfigurálva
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

// ─── ADS1115 az I2C-buszon ────────────────────────────────────────────────────
// Saját, alacsony prioritású taszk (core 0) méri a bekapcsolt csatornákat sorban: egyszeri mérés,
// egyvégű AINx-GND, ±4,096 V, 860 minta/s (~1,2 ms csatornánként). A motor csak a legutóbbi értéket
// olvassa (hal_ads_read), így az I2C sosem állítja meg a 2 kHz-es ciklust. A cím: az első válaszoló
// 0x48..0x4B közül; ha a chip eltűnik, 0,5 s-onként újra keresi.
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
        // OS=1 (indít), MUX=1xx (AINx-GND), PGA=001 (±4,096 V), MODE=1 (egyszeri), DR=111 (860/s), komparátor ki
        uint16_t cfg = (uint16_t)(0x8000u | ((4u + nx) << 12) | (1u << 9) | (1u << 8) | (7u << 5) | 3u), st = 0, raw = 0;
        bool ok = ads_w16(dev, 1, cfg);
        if (ok) {
            vTaskDelay(1);                                       // a mérés ~1,16 ms: addig aludjunk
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

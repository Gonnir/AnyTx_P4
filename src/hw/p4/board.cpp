// A Guition JC4880P443 (ESP32-P4) saját része: lásd hw/board.h
#include "../log.h"
#include <Arduino.h>
#include <SD_MMC.h>
#include "../board.h"
#include "../i2c_bus.h"
#include "board_pins.h"

const char* board_name() { return "ESP32-P4, JC4880P443"; }

int hosted_mem_setup();                                 // hosted_mem_esp.cpp
int hosted_bounce_setup();
static int g_hp = 0, g_hb = 0;
void board_early_init() {
    g_hp = hosted_mem_setup();                          // az ESP-Hosted DMA-pufferei a PSRAM-ba
    g_hb = hosted_bounce_setup();                       // az SDIO-átjáró belső pufferei, amíg van DMA-RAM
}
void board_early_log() { Log.printf("hosted: %d allocator entry patched to PSRAM, %d/3 bounce buffers (Wi-Fi + SD)\n", g_hp, g_hb); }

// ── SD: SDMMC, 4 bit, a P4 natív slot-0 lábain; a kártya tápja a belső LDO 4-es csatornája ──
bool board_sd_mount() {
    SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0, PIN_SD_D1, PIN_SD_D2, PIN_SD_D3);
    SD_MMC.setPowerChannel(SD_LDO_CHAN);
    return SD_MMC.begin("/sdcard", false, false, 40000)    // 4 bit, nem formáz, 40 MHz
        || SD_MMC.begin("/sdcard", false, false, 20000);
}
uint64_t board_sd_bytes() { return SD_MMC.cardSize(); }
fs::FS&  board_sd_fs() { return SD_MMC; }

// ── ES8311 kodek (I2C 0x18), szolga mód: az MCLK/BCLK/LRCK a P4-ről jön ──────────────
// A regiszterértékek az Espressif es8311 driveréből (esp-bsp / esp_codec_dev) valók, 256*fs MCLK-hoz.
static i2c_master_dev_handle_t g_es = nullptr;
static bool es_w(uint8_t r, uint8_t v) { uint8_t b[2] = { r, v }; return i2c_write(g_es, b, 2); }
static bool es8311_init() {
    if (!i2c_probe(ES8311_ADDR)) { Log.println("audio: ES8311 not found"); return false; }
    g_es = i2c_dev(ES8311_ADDR, 100000);
    bool ok = es_w(0x00, 0x1F); delay(20);           // reset
    ok &= es_w(0x00, 0x00);
    ok &= es_w(0x45, 0x00);
    ok &= es_w(0x01, 0x3F);                          // MCLK a lábról, minden órajel be
    ok &= es_w(0x02, 0x00);                          // pre-div 1, pre-mult 1 (MCLK = 256*fs)
    ok &= es_w(0x03, 0x10); ok &= es_w(0x04, 0x10);  // ADC / DAC túlmintavételezés
    ok &= es_w(0x05, 0x00);                          // ADC/DAC órajelosztó 1
    ok &= es_w(0x06, 0x03); ok &= es_w(0x07, 0x00); ok &= es_w(0x08, 0xFF);
    ok &= es_w(0x09, 0x0C); ok &= es_w(0x0A, 0x0C);  // SDP be/ki: I2S, 16 bit
    ok &= es_w(0x0B, 0x00); ok &= es_w(0x0C, 0x00);
    ok &= es_w(0x10, 0x1F); ok &= es_w(0x11, 0x7F);
    ok &= es_w(0x00, 0x80);                          // bekapcsolás, szolga mód
    ok &= es_w(0x0D, 0x01);                          // analóg rész be
    ok &= es_w(0x0E, 0x02);
    ok &= es_w(0x12, 0x00);                          // DAC be
    ok &= es_w(0x13, 0x10);                          // kimeneti meghajtó be
    ok &= es_w(0x1C, 0x6A);
    ok &= es_w(0x37, 0x08);                          // DAC EQ kikerülése
    ok &= es_w(0x32, 0xBF);                          // DAC hangerő 0 dB (a hangerőt a szoftver állítja)
    ok &= es_w(0x31, 0x00);                          // némítás ki
    Log.printf("audio: ES8311 %s\n", ok ? "ready" : "init FAILED");
    return ok;
}

void board_amp_mute() { pinMode(PIN_PA_EN, OUTPUT); digitalWrite(PIN_PA_EN, LOW); }
bool board_codec_begin() {
    if (!es8311_init()) return false;
    digitalWrite(PIN_PA_EN, HIGH); return true;
}

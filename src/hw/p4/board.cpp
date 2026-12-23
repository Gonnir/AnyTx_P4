// The own part of the Guition JC4880P443 (ESP32-P4): see hw/board.h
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
    g_hp = hosted_mem_setup();                          // the DMA buffers of ESP-Hosted into PSRAM
    g_hb = hosted_bounce_setup();                       // the internal buffers of the SDIO bridge while there is DMA RAM
}
void board_early_log() { Log.printf("hosted: %d allocator entry patched to PSRAM, %d/3 bounce buffers (Wi-Fi + SD)\n", g_hp, g_hb); }

// ── SD: SDMMC, 4 bit, on the P4's native slot 0 pins; the card is powered from channel 4 of the internal LDO ──
bool board_sd_mount() {
    SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0, PIN_SD_D1, PIN_SD_D2, PIN_SD_D3);
    SD_MMC.setPowerChannel(SD_LDO_CHAN);
    return SD_MMC.begin("/sdcard", false, false, 40000)    // 4 bit, does not format, 40 MHz
        || SD_MMC.begin("/sdcard", false, false, 20000);
}
uint64_t board_sd_bytes() { return SD_MMC.cardSize(); }
fs::FS&  board_sd_fs() { return SD_MMC; }

// ── ES8311 codec (I2C 0x18), slave mode: MCLK/BCLK/LRCK come from the P4 ──────────────
// The register values come from Espressif's es8311 driver (esp-bsp / esp_codec_dev), for an MCLK of 256*fs.
static i2c_master_dev_handle_t g_es = nullptr;
static bool es_w(uint8_t r, uint8_t v) { uint8_t b[2] = { r, v }; return i2c_write(g_es, b, 2); }
static bool es8311_init() {
    if (!i2c_probe(ES8311_ADDR)) { Log.println("audio: ES8311 not found"); return false; }
    g_es = i2c_dev(ES8311_ADDR, 100000);
    bool ok = es_w(0x00, 0x1F); delay(20);           // reset
    ok &= es_w(0x00, 0x00);
    ok &= es_w(0x45, 0x00);
    ok &= es_w(0x01, 0x3F);                          // MCLK from the pin, every clock on
    ok &= es_w(0x02, 0x00);                          // pre-div 1, pre-mult 1 (MCLK = 256*fs)
    ok &= es_w(0x03, 0x10); ok &= es_w(0x04, 0x10);  // ADC / DAC oversampling
    ok &= es_w(0x05, 0x00);                          // ADC/DAC clock divider 1
    ok &= es_w(0x06, 0x03); ok &= es_w(0x07, 0x00); ok &= es_w(0x08, 0xFF);
    ok &= es_w(0x09, 0x0C); ok &= es_w(0x0A, 0x0C);  // SDP in/out: I2S, 16 bit
    ok &= es_w(0x0B, 0x00); ok &= es_w(0x0C, 0x00);
    ok &= es_w(0x10, 0x1F); ok &= es_w(0x11, 0x7F);
    ok &= es_w(0x00, 0x80);                          // power on, slave mode
    ok &= es_w(0x0D, 0x01);                          // analog part on
    ok &= es_w(0x0E, 0x02);
    ok &= es_w(0x12, 0x00);                          // DAC be
    ok &= es_w(0x13, 0x10);                          // output driver on
    ok &= es_w(0x1C, 0x6A);
    ok &= es_w(0x37, 0x08);                          // bypassing the DAC EQ
    ok &= es_w(0x32, 0xBF);                          // DAC volume 0 dB (the volume is set by software)
    ok &= es_w(0x31, 0x00);                          // mute off
    Log.printf("audio: ES8311 %s\n", ok ? "ready" : "init FAILED");
    return ok;
}

void board_amp_mute() { pinMode(PIN_PA_EN, OUTPUT); digitalWrite(PIN_PA_EN, LOW); }
bool board_codec_begin() {
    if (!es8311_init()) return false;
    digitalWrite(PIN_PA_EN, HIGH); return true;
}

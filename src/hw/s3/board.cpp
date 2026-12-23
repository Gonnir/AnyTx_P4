// The own part of the Guition JC3248W535 (ESP32-S3): see hw/board.h
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include "../board.h"
#include "board_pins.h"
#include "psram_code.h"
#include "../log.h"
#include <soc/rtc_cntl_reg.h>

const char* board_name() { return "ESP32-S3, JC3248W535"; }
// The switch of the USB pins is in the RTC domain and survives a software restart: it should belong to USB-Serial/JTAG after a USB host run too.
void board_early_init() { CLEAR_PERI_REG_MASK(RTC_CNTL_USB_CONF_REG, RTC_CNTL_SW_HW_USB_PHY_SEL | RTC_CNTL_SW_USB_PHY_SEL | RTC_CNTL_USB_PAD_ENABLE); psram_code_begin(); }
void board_early_log() { Log.printf("code: %s\n", psram_code_status()); }

// ── SD: SPI3 (the display is on SPI2) ──
static SPIClass g_sdSpi(HSPI);
bool board_sd_mount() {
    g_sdSpi.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
    return SD.begin(PIN_SD_CS, g_sdSpi, 20000000, "/sdcard");
}
uint64_t board_sd_bytes() { return SD.cardSize(); }
fs::FS&  board_sd_fs() { return SD; }

// ── Sound: the amplifier gets the I2S directly, there is nothing to configure ──
void board_amp_mute() {}
bool board_codec_begin() { return true; }

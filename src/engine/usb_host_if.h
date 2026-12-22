#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  USB host – a motor és a USB-verem közötti felület
//
//  Az RP2040-en ez a TinyUSB host volt (tuh_*_cb callbackek a Core1-en). Az ESP32-P4-en az ESP-IDF
//  USB Host Library fut (usb_host_esp.cpp), a saját taszkjaiban. A felület ugyanaz a szerep: a verem
//  a lenti usbcb_* függvényeket hívja (a motor valósítja meg, engine_main.cpp), ezek csak "színpadra
//  tesznek" (a dekódolás a motor taszkjában történik, mint az RP2040-en a Core0-n).
//
//  Támogatott eszközök (ahogy az RP2040-es változatban):
//    HID (gamepad, joystick, EdgeTX rádió, T8L joystick módban, PS3/PS4/PS5 pad)
//    Xbox 360 (XInput, vendor class FF/5D/01) és Xbox One/Series (GIP, FF/47/D0)
//    CDC-ACM (Radiomaster T8L CRSF soros módban, 400000 baud)
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>

// ── A verem hívja (USB-taszk környezet: rövid, nem blokkoló műveletek) ──────────
void usbcb_mount(uint8_t dev, uint16_t vid, uint16_t pid);                       // támogatott interfészű eszköz jött
void usbcb_umount(uint8_t dev);
void usbcb_hid_mount(uint8_t dev, uint8_t inst, const uint8_t* desc, uint16_t len);   // desc lehet nullptr (len = 0)
void usbcb_hid_umount(uint8_t dev, uint8_t inst);
void usbcb_hid_report(uint8_t dev, uint8_t inst, const uint8_t* r, uint16_t len);
void usbcb_xinput_mount(uint8_t dev, bool gip);
void usbcb_xinput_umount(uint8_t dev);
void usbcb_xinput_report(uint8_t dev, bool gip, const uint8_t* r, uint16_t len);
void usbcb_cdc_mount(uint8_t dev);
void usbcb_cdc_umount(uint8_t dev);
void usbcb_cdc_rx(const uint8_t* d, uint32_t n);

// ── A motor hívja ────────────────────────────────────────────────────────────────
bool     usbh_begin();                                   // telepíti a vermet és elindítja a taszkokat
bool     usbh_hid_set_report(uint8_t dev, uint8_t inst, uint8_t report_id, uint8_t type,
                             const uint8_t* data, uint16_t len);   // aszinkron (callbackből is hívható)
void     usbh_set_stall_recovery(bool en);               // csend esetén az IN-végpont újraindítása (lásd AppConfig)
bool     usbh_xinput_active();                           // Xbox pad csatlakoztatva (a HID reportokat ilyenkor eldobjuk)
uint32_t usbh_heartbeat();                               // a USB-taszk minden körben növeli (a motor figyeli)

#define USB_HID_REPORT_TYPE_FEATURE 3

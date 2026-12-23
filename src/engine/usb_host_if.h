#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  USB host – the interface between the engine and the USB stack
//
//  On the RP2040 this was the TinyUSB host (tuh_*_cb callbacks on Core1). On the ESP32-P4 the ESP-IDF
//  USB Host Library runs (usb_host_esp.cpp), in its own tasks. The interface has the same role: the stack
//  calls the usbcb_* functions below (implemented by the engine, engine_main.cpp), and these only "stage"
//  the data (decoding happens in the engine's task, as on Core0 of the RP2040).
//
//  Supported devices (as in the RP2040 version):
//    HID (gamepad, joystick, EdgeTX radio, T8L in joystick mode, PS3/PS4/PS5 pad)
//    Xbox 360 (XInput, vendor class FF/5D/01) and Xbox One/Series (GIP, FF/47/D0)
//    CDC-ACM (Radiomaster T8L in CRSF serial mode, 400000 baud)
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>

// ── Called by the stack (USB task context: short, non-blocking operations) ──────────
void usbcb_mount(uint8_t dev, uint16_t vid, uint16_t pid);                       // a device with a supported interface has arrived
void usbcb_umount(uint8_t dev);
void usbcb_hid_mount(uint8_t dev, uint8_t inst, const uint8_t* desc, uint16_t len);   // desc may be nullptr (len = 0)
void usbcb_hid_umount(uint8_t dev, uint8_t inst);
void usbcb_hid_report(uint8_t dev, uint8_t inst, const uint8_t* r, uint16_t len);
void usbcb_xinput_mount(uint8_t dev, bool gip);
void usbcb_xinput_umount(uint8_t dev);
void usbcb_xinput_report(uint8_t dev, bool gip, const uint8_t* r, uint16_t len);
void usbcb_cdc_mount(uint8_t dev);
void usbcb_cdc_umount(uint8_t dev);
void usbcb_cdc_rx(const uint8_t* d, uint32_t n);

// ── Called by the engine ────────────────────────────────────────────────────────────────
bool     usbh_begin();                                   // installs the stack and starts the tasks
bool     usbh_hid_set_report(uint8_t dev, uint8_t inst, uint8_t report_id, uint8_t type,
                             const uint8_t* data, uint16_t len);   // asynchronous (can be called from a callback too)
void     usbh_set_stall_recovery(bool en);               // restarting the IN endpoint on silence (see AppConfig)
bool     usbh_xinput_active();                           // Xbox pad connected (HID reports are dropped in that case)
uint32_t usbh_heartbeat();                               // increased by the USB task in every round (watched by the engine)

#define USB_HID_REPORT_TYPE_FEATURE 3

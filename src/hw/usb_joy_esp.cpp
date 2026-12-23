// ═══════════════════════════════════════════════════════════════════════════════
//  USB joystick (OutputMode::USB_JOY): the "High speed" USB-C port becomes a HID device,
//  and appears on the PC as the "AnyTx Joystick" game controller (Windows: joy.cpl, Linux: /dev/input/js*,
//  macOS: HID gamepad). No driver is needed.
//
//  8 axes (X, Y, Z, Rx, Ry, Rz, Slider, Dial; 16 bit, ±32767) + 32 buttons, without a report id,
//  20 bytes. The mapping of the channels is in joyFromChannels() in config.h.
//
//  The engine (2 kHz) only writes the latest state; sending is done by a small task: on a change
//  immediately (at 1 kHz at most), with an unchanged state every 100 ms (sign of life).
//  TinyUSB belongs to the Arduino core (USB.h / USBHID.h): on the P4 it runs on the HS OTG (rhport 1).
// ═══════════════════════════════════════════════════════════════════════════════
#include "log.h"
#include <Arduino.h>
#include <USB.h>
#include <USBHID.h>
#include <USBCDC.h>
#include "tusb.h"
#include "../engine/hal.h"
#include "board_pins.h"

namespace {

const uint8_t DESC[] = {
    0x05, 0x01,             // Usage Page (Generic Desktop)
    0x09, 0x04,             // Usage (Joystick)
    0xA1, 0x01,             // Collection (Application)
    0x05, 0x01,             //   Usage Page (Generic Desktop)
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32,   // X, Y, Z
    0x09, 0x33, 0x09, 0x34, 0x09, 0x35,   // Rx, Ry, Rz
    0x09, 0x36, 0x09, 0x37,               // Slider, Dial
    0x16, 0x01, 0x80,       //   Logical Minimum (-32767)
    0x26, 0xFF, 0x7F,       //   Logical Maximum (32767)
    0x75, 0x10,             //   Report Size (16)
    0x95, 0x08,             //   Report Count (8)
    0x81, 0x02,             //   Input (Data, Variable, Absolute)
    0x05, 0x09,             //   Usage Page (Button)
    0x19, 0x01,             //   Usage Minimum (1)
    0x29, 0x20,             //   Usage Maximum (32)
    0x15, 0x00,             //   Logical Minimum (0)
    0x25, 0x01,             //   Logical Maximum (1)
    0x75, 0x01,             //   Report Size (1)
    0x95, 0x20,             //   Report Count (32)
    0x81, 0x02,             //   Input (Data, Variable, Absolute)
    0xC0                    // End Collection
};
static_assert(sizeof(JoyReport) == 20, "JoyReport");

class JoyDev : public USBHIDDevice {
public:
    uint16_t _onGetDescriptor(uint8_t* buf) override { memcpy(buf, DESC, sizeof DESC); return sizeof DESC; }
};

USBHID       g_hid;
JoyDev       g_dev;
TaskHandle_t g_task = nullptr;
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
JoyReport    g_cur = {}, g_sent = {};
volatile bool g_dirty = true;

void joy_task(void*) {
    uint32_t last = 0;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
        if (!tud_mounted() || tud_suspended() || !g_hid.ready()) continue;
        JoyReport r;
        portENTER_CRITICAL(&g_mux); r = g_cur; bool dirty = g_dirty; g_dirty = false; portEXIT_CRITICAL(&g_mux);
        bool changed = dirty && memcmp(&r, &g_sent, sizeof r) != 0;
        if (!changed && millis() - last < 100) continue;
        if (g_hid.SendReport(0, &r, sizeof r, 4)) { g_sent = r; last = millis(); }
        else { portENTER_CRITICAL(&g_mux); g_dirty = true; portEXIT_CRITICAL(&g_mux); }
        vTaskDelay(1);                                   // ~1 kHz at most: the PC does not read faster anyway
    }
}

} // namespace

bool hal_joy_begin() {
    if (g_task) return true;
    USBHID::addDevice(&g_dev, sizeof DESC);
    g_hid.begin();
    if (BOARD_USB_SHARED) {                              // a single port: beside the joystick there is a serial port too (log, upload)
        USBCDC* cdc = new USBCDC(0);
        cdc->setTxTimeoutMs(0); cdc->begin(115200);
        Log.addPort(cdc);
    }
    USB.VID(0x1209); USB.PID(BOARD_USB_SHARED ? 0x0008 : 0x0007);                    // pid.codes test id (for one's own device, not for distribution)
    USB.manufacturerName("AnyTx");
    USB.productName("AnyTx Joystick");
    USB.serialNumber(BOARD_USB_SERIAL);
    bool ok = USB.begin();
    xTaskCreatePinnedToCore(joy_task, "usbjoy", 3072, nullptr, 5, &g_task, 0);
    Log.printf("usb: joystick mode on " BOARD_USB_PORT " (%s)\n", ok ? "started" : "start FAILED");
    return ok;
}

void hal_joy_send(const JoyReport& r) {
    if (!g_task) return;
    bool notify = false;
    portENTER_CRITICAL(&g_mux);
    if (memcmp(&r, &g_cur, sizeof r)) { g_cur = r; g_dirty = true; notify = true; }
    portEXIT_CRITICAL(&g_mux);
    if (notify) xTaskNotifyGive(g_task);
}

bool hal_joy_mounted() { return g_task && tud_mounted() && !tud_suspended(); }

// ═══════════════════════════════════════════════════════════════════════════════
//  Unused classes of TinyUSB: empty implementation because of the internal RAM.
//
//  Arduino's TinyUSB library links in every class (network, mass storage, DFU, HID host), and these take about 17 KB of
//  static buffers from internal RAM even if the firmware does not use them. If the linker finds their entry points
//  here, it does not pull in the library's objects. On TinyUSB AnyTx uses only a HID joystick and CDC
//  (hw/usb_joy_esp.cpp); the controllers are handled by the ESP-IDF USB Host (hw/usb_host_esp.cpp).
//  The audio class (6 KB) cannot be left out this way, because Arduino's USB core refers to it.
//  If one of the classes is needed some day, its block here has to be deleted, otherwise there is a "multiple definition" error.
// ═══════════════════════════════════════════════════════════════════════════════
#include "tusb_option.h"
#include "common/tusb_common.h"

#define NO_CLASS(p) \
    void     p##_init(void) {} \
    bool     p##_deinit(void) { return true; } \
    void     p##_reset(uint8_t rhport) { (void)rhport; } \
    uint16_t p##_open(uint8_t rhport, tusb_desc_interface_t const* d, uint16_t n) { (void)rhport; (void)d; (void)n; return 0; } \
    bool     p##_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const* r) { (void)rhport; (void)stage; (void)r; return false; }
#define NO_XFER(f) bool f(uint8_t rhport, uint8_t ep, xfer_result_t r, uint32_t n) { (void)rhport; (void)ep; (void)r; (void)n; return false; }

NO_CLASS(netd)      NO_XFER(netd_xfer_cb)
NO_CLASS(mscd)      NO_XFER(mscd_xfer_cb)
NO_CLASS(dfu_moded)

bool     hidh_init(void) { return true; }
bool     hidh_deinit(void) { return true; }
uint16_t hidh_open(uint8_t rhport, uint8_t dev, tusb_desc_interface_t const* d, uint16_t n) { (void)rhport; (void)dev; (void)d; (void)n; return 0; }
bool     hidh_set_config(uint8_t dev, uint8_t itf) { (void)dev; (void)itf; return false; }
NO_XFER(hidh_xfer_cb)
void     hidh_close(uint8_t dev) { (void)dev; }

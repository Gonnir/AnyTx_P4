// ═══════════════════════════════════════════════════════════════════════════════
//  A TinyUSB nem használt osztályai: üres megvalósítás a belső RAM miatt.
//
//  Az Arduino TinyUSB-könyvtára minden osztályt beköt (hálózat, háttértár, DFU, HID host), és ezek kb. 17 KB
//  statikus puffert visznek a belső RAM-ból akkor is, ha a firmware nem használja őket. Ha a linker itt megtalálja a
//  belépési pontjaikat, a könyvtár objektumait nem húzza be. Az AnyTx TinyUSB-n csak HID joystickot és CDC-t használ
//  (hw/usb_joy_esp.cpp); a vezérlőket az ESP-IDF USB Host kezeli (hw/usb_host_esp.cpp).
//  A hangosztályt (6 KB) nem lehet így kihagyni, mert az Arduino USB-magja hivatkozik rá.
//  Ha egyszer valamelyik osztály kell, az itteni blokkját törölni kell, különben "multiple definition" hibát ad.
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

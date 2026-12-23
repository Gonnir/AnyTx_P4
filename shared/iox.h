#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  RP2040-Zero I/O expander: the serial protocol. Used by the expander (rp2040_io/), the engine and the simulator.
//
//  Pins of the RP2040-Zero (Waveshare), all on the edge of the board:
//    GP0        UART TX -> AnyTx (S3: IO44, P4: IO31)         GP1  UART RX (reserved)
//    GP2..GP15  14 buttons / switches, pull to GND (internal pull-up)
//    GP26..GP29 4 potentiometers: between 3V3 and GND, the wiper on the pin
//    GP16       the board's own WS2812 LED (status)
//
//  Line: 115200 8N1, only the expander transmits, one 18-byte frame every 5 ms (200 Hz) (~1.6 ms):
//    A5 5A | ver | len | seq fw btn_lo btn_hi adc0_lo adc0_hi ... adc3_hi | crc_lo crc_hi
//  CRC16-CCITT-FALSE over ver..payload. Unknown version or length: the frame is dropped.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stddef.h>

#define IOX_BAUD       115200
#define IOX_PERIOD_US  5000
#define IOX_SYNC1      0xA5
#define IOX_SYNC2      0x5A
#define IOX_VERSION    1
#define IOX_FW         1
#define IOX_BTNS       14          // GP2..GP15 -> bit 0..13
#define IOX_BTN_GPIO0  2
#define IOX_ADCS       4           // GP26..GP29
#define IOX_ADC_GPIO0  26
#define IOX_ADC_MAX    32760       // average of the 12-bit ADC * 8
#define IOX_PAYLOAD    12
#define IOX_FRAME_LEN  (4 + IOX_PAYLOAD + 2)

struct IoxState {
    uint8_t  seq = 0, fw = 0;
    uint16_t buttons = 0;          // bit i = GP(2+i) pressed
    uint16_t adc[IOX_ADCS] = {};   // 0..IOX_ADC_MAX
};

static inline uint16_t iox_crc16(const uint8_t* d, size_t n) {
    uint16_t c = 0xFFFF;
    while (n--) { c ^= (uint16_t)((uint16_t)*d++ << 8); for (int i = 0; i < 8; i++) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1); }
    return c;
}
static inline size_t iox_encode(const IoxState& s, uint8_t out[IOX_FRAME_LEN]) {
    uint8_t* p = out;
    *p++ = IOX_SYNC1; *p++ = IOX_SYNC2; *p++ = IOX_VERSION; *p++ = IOX_PAYLOAD;
    *p++ = s.seq; *p++ = s.fw; *p++ = (uint8_t)s.buttons; *p++ = (uint8_t)(s.buttons >> 8);
    for (int i = 0; i < IOX_ADCS; i++) { *p++ = (uint8_t)s.adc[i]; *p++ = (uint8_t)(s.adc[i] >> 8); }
    uint16_t c = iox_crc16(out + 2, 2 + IOX_PAYLOAD);
    *p++ = (uint8_t)c; *p++ = (uint8_t)(c >> 8);
    return IOX_FRAME_LEN;
}

// Byte-by-byte receiver. After a bad frame it keeps looking for the start of the next one in the bytes already received, so a noise
// byte costs at most one frame.
class IoxParser {
public:
    bool push(uint8_t b, IoxState& out) {
        _b[_n++] = b;
        while (_n) {
            if (!prefix_ok()) { drop(1); continue; }
            if (_n < IOX_FRAME_LEN) return false;
            uint16_t c = (uint16_t)(_b[IOX_FRAME_LEN - 2] | (_b[IOX_FRAME_LEN - 1] << 8));
            if (c != iox_crc16(_b + 2, 2 + IOX_PAYLOAD)) { bad++; drop(1); continue; }
            out.seq = _b[4]; out.fw = _b[5];
            out.buttons = (uint16_t)((_b[6] | (_b[7] << 8)) & ((1u << IOX_BTNS) - 1));
            for (int i = 0; i < IOX_ADCS; i++) { uint16_t v = (uint16_t)(_b[8 + i * 2] | (_b[9 + i * 2] << 8)); out.adc[i] = v > IOX_ADC_MAX ? IOX_ADC_MAX : v; }
            good++; _n = 0; return true;
        }
        return false;
    }
    uint32_t good = 0, bad = 0;
private:
    bool prefix_ok() const {
        static const uint8_t H[4] = { IOX_SYNC1, IOX_SYNC2, IOX_VERSION, IOX_PAYLOAD };
        for (uint8_t i = 0; i < _n && i < 4; i++) if (_b[i] != H[i]) return false;
        return true;
    }
    void drop(uint8_t k) { for (uint8_t i = k; i < _n; i++) _b[i - k] = _b[i]; _n = (uint8_t)(_n - k); }
    uint8_t _b[IOX_FRAME_LEN] = {}, _n = 0;
};

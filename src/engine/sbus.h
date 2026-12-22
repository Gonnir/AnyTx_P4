#pragma once
#include <stdint.h>
#include <string.h>
#include "config.h"

// SBUS-vevő: 25 bájtos keretek (0F, 22 bájt = 16 x 11 bit, jelzők, zárójel), CRC nélkül. Mivel a 0F az adatban is előfordul, a
// keret eleje kétféleképp biztosított: a keretek közti csend (a hívó gap()-et hív) új keretet kezd, és egy hibás keret után a
// pufferben a következő 0F-től próbáljuk újra. Enélkül egy menet közben induló vétel álló botoknál örökre elcsúszva maradhatna.
class SbusParser {
public:
    uint32_t good = 0, bad = 0;
    // Zárójel: 00, SBUS2-nél 04 / 14 / 24 / 34; a jelzőbájt felső négy bitje mindig 0.
    static bool valid(const uint8_t* f) { return f[0] == SBUS_HEADER && (f[24] == SBUS_FOOTER || (f[24] & 0xCF) == 0x04) && !(f[23] & 0xF0); }
    void gap() { if (_n) bad++; _n = 0; }
    void reset() { _n = 0; good = bad = 0; }
    // true: egy ép keret; ch: 16 csatorna nyers értéke (0..2047), flags: SBUS_FLAG_*
    bool push(uint8_t b, uint16_t ch[16], uint8_t& flags) {
        if (_n == 0 && b != SBUS_HEADER) return false;
        _b[_n++] = b;
        if (_n < SBUS_FRAME_LEN) return false;
        if (!valid(_b)) {
            bad++;
            uint8_t k = 1; while (k < _n && _b[k] != SBUS_HEADER) k++;
            _n = (uint8_t)(_n - k); memmove(_b, _b + k, _n);
            return false;
        }
        const uint8_t* d = &_b[1]; uint32_t bits = 0; int n = 0;
        for (int i = 0; i < 16; i++) { while (n < 11) { bits |= (uint32_t)*d++ << n; n += 8; } ch[i] = bits & 0x7FF; bits >>= 11; n -= 11; }
        flags = _b[23]; _n = 0; good++;
        return true;
    }
private:
    uint8_t _b[SBUS_FRAME_LEN] = {}, _n = 0;
};

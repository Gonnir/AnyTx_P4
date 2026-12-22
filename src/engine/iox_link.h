#pragma once
// Az RP2040-es I/O-bővítő vétele (shared/iox.h). A portját a HAL adja (hal_iox_port): az S3-on
// saját, a P4-en az AUX-UART, ezért ott csak akkor él, ha azt a bemeneti mód nem használja (SBUS / CRSF-vevő / Pot-Btn UART). Kiesés után LOST_MS-ig az utolsó állapot marad.
#include "hal.h"
#include "iox.h"

enum IoxStatus : uint8_t { IOX_OFF = 0, IOX_SEARCHING = 1, IOX_OK = 2 };

class IoxLink {
public:
    static const uint32_t LOST_MS = 250;
    void begin(AuxPort* p) { _p = p; _ps = IoxParser{}; _s = IoxState{}; _st = p ? IOX_SEARCHING : IOX_OFF; if (p) p->begin(IOX_BAUD, AuxFormat::IOX_8N1); }
    void poll(uint32_t now) {
        if (!_p) return;
        uint16_t budget = 128;
        while (budget-- && _p->available()) { int b = _p->read(); if (b < 0) break; if (_ps.push((uint8_t)b, _s)) { _last = now; _st = IOX_OK; } }
        if (_st == IOX_OK && now - _last > LOST_MS) { _st = IOX_SEARCHING; _s = IoxState{}; }
    }
    uint8_t  status()  const { return _st; }
    uint32_t frames()  const { return _ps.good; }
    uint32_t errors()  const { return _ps.bad; }          // hibás CRC
    const IoxState& state() const { return _s; }
    bool     ok()      const { return _st == IOX_OK; }
    uint16_t buttons() const { return ok() ? _s.buttons : 0; }
    int      adc(uint8_t i) const { return ok() && i < IOX_ADCS ? _s.adc[i] : -1; }
private:
    AuxPort* _p = nullptr; IoxParser _ps; IoxState _s; uint32_t _last = 0; uint8_t _st = IOX_OFF;
};

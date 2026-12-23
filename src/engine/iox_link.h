#pragma once
// Receiver of the RP2040 I/O expander (shared/iox.h). Its port comes from the HAL (hal_iox_port): its own on the S3,
// the AUX UART on the P4, so there it is alive only if the input mode does not use that (SBUS / CRSF receiver / Pot-Btn UART). After a dropout the last state stays for LOST_MS.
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
    uint32_t errors()  const { return _ps.bad; }          // bad CRC
    const IoxState& state() const { return _s; }
    bool     ok()      const { return _st == IOX_OK; }
    uint16_t buttons() const { return ok() ? _s.buttons : 0; }
    int      adc(uint8_t i) const { return ok() && i < IOX_ADCS ? _s.adc[i] : -1; }
private:
    AuxPort* _p = nullptr; IoxParser _ps; IoxState _s; uint32_t _last = 0; uint8_t _st = IOX_OFF;
};

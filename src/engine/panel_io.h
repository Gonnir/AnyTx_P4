#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Panel I/O: a panel JP1 tüskesorára közvetlenül kötött gombok és potméterek.
//
//  Egy láb = egy gomb vagy egy tengely (nincs mátrix / multiplexelés). A lábak funkciója globális
//  (AppConfig.pio[], a bekötés a lapé), a használatuk profilonként kapcsolható (AppConfig.panel_io_on).
//  A motor taszkja hívja minden ciklusban (2 kHz), így a bemenet ~0,5 ms alatt jut a keverőbe.
//
//  Gomb:    a változást azonnal elfogadja (nincs késleltetés), utána 15 ms-ig nem enged újabb váltást
//           (pergésmentesítés). Alapból GND-re húz (belső felhúzó), "invert"-tel 3V3-ra (belső lehúzó).
//  Tengely: 12 bites ADC, exponenciális simítás (~1 ms időállandó), kalibráció (min / közép / max),
//           holtsáv a közép körül, opcionális fordítás.
//  ADS1115: a 7 láb után a 7..10. hely az I2C-s ADS1115 A0..A3 bemenete (csak tengely, 0..32767 nyers
//           tartomány). A mérést a HAL háttértaszkja végzi; itt csak a legutóbbi értéket vesszük át
//           (simítás nélkül: a chip maga átlagol). Ha a chip nem válaszol, a tengely középen marad.
//  Bővítő:  a 11..14. hely az RP2040 I/O-bővítő négy potmétere, a 7..20. gomb a 14 gombja (iox_link.h, 200 Hz). A
//           gombokra ugyanaz a pergésmentesítés él. Kiesésnél a gombok elengedettek, a potméterek középen vannak; hogy a
//           csatornák ilyenkor failsafe-be menjenek, arról az engine_main.cpp gondoskodik.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <string.h>
#include "hal.h"
#include "config.h"
#include "iox_link.h"

class PanelIO {
public:
    static const uint32_t DEBOUNCE_MS = 15;

    // A konfiguráció változásakor újra beállítja a lábakat (olcsó összehasonlítás minden ciklusban).
    void configure(const AppConfig& ac) {
        uint8_t mask = 0;
        for (uint8_t k = 0; k < PANEL_ADS_CH; k++) {
            const PanelPinCfg& c = ac.ads[k]; uint8_t i = PANEL_IO_PINS + k;
            if (c.func == PanelFunc::AXIS) mask |= (uint8_t)(1u << k);
            if (!_have || c.func != _applied[i].func) { _raw[i] = 0; _val[i] = 0; }
            _applied[i] = c;
        }
        if (!_have || mask != _adsMask) { hal_ads_config(mask); _adsMask = mask; }
        for (uint8_t k = 0; k < PANEL_IOX_CH; k++) _applied[PANEL_IOX0 + k] = ac.iox[k];
        for (uint8_t i = 0; i < PANEL_IO_PINS; i++) {
            const PanelPinCfg& c = ac.pio[i];
            if (_have && c.func == _applied[i].func && c.invert == _applied[i].invert) { _applied[i] = c; continue; }
            hal_pio_setup(PANEL_IO_GPIO[i], (uint8_t)c.func, c.func == PanelFunc::BUTTON && c.invert);
            _applied[i] = c;
            _filt[i] = -1; _btn &= ~(1UL << i); _lock[i] = 0; _raw[i] = 0; _val[i] = 0;
        }
        _have = true;
    }

    // Egy mintavétel; now = ms
    void sample(uint32_t now, const IoxLink& iox) {
        for (uint8_t i = 0; i < PANEL_SLOTS; i++) {
            const PanelPinCfg& c = _applied[i];
            if (i >= PANEL_IO_PINS) {
                int r = c.func != PanelFunc::AXIS ? -1 : panelSlotIsIox(i) ? iox.adc((uint8_t)(i - PANEL_IOX0)) : hal_ads_read((uint8_t)(i - PANEL_IO_PINS));
                if (r < 0) { _raw[i] = 0; _val[i] = 0; continue; }
                _raw[i] = (int16_t)r; _val[i] = calibrate(r, c);
                continue;
            }
            if (c.func == PanelFunc::BUTTON) {
                int lv = hal_pio_read(PANEL_IO_GPIO[i], 1);
                if (lv < 0) continue;
                _raw[i] = (int16_t)lv;
                bool pressed = c.invert ? lv != 0 : lv == 0;
                debounce(i, pressed, now);
                _val[i] = ((_btn >> i) & 1u) ? 32767 : -32768;        // tengelyként: két állású kapcsoló
            } else if (c.func == PanelFunc::AXIS) {
                int r = hal_pio_read(PANEL_IO_GPIO[i], 2);
                if (r < 0) continue;
                // simítás: y += (x - y) / 2, 16-szoros felbontással (2 kHz-en ~1 ms időállandó)
                int32_t x = (int32_t)r << 4;
                _filt[i] = _filt[i] < 0 ? x : _filt[i] + (x - _filt[i]) / 2;
                _raw[i] = (int16_t)((_filt[i] + 8) >> 4);
                _val[i] = calibrate(_raw[i], c);
            } else {
                _raw[i] = 0; _val[i] = 0;
            }
        }
        // élre billenő (sticky) állapot a gombokhoz
        for (uint8_t k = 0; k < PANEL_IOX_BTN; k++) debounce((uint8_t)(PANEL_IO_PINS + k), (iox.buttons() >> k) & 1u, now);
        uint32_t rising = _btn & ~_prev; _prev = _btn;
        for (uint8_t i = 0; i < PANEL_BTNS; i++) if (rising & (1UL << i)) _tgl[i] = !_tgl[i];
    }

    // A nyers ADC-érték (0..4095) -> -32768..32767 a kalibrációval, holtsávval és fordítással.
    static int16_t calibrate(int32_t raw, const PanelPinCfg& c) {
        int32_t lo = c.min, mid = c.center, hi = c.max, v;
        if (raw >= mid) v = hi > mid ? ((raw - mid) * 32767) / (hi - mid) : 0;
        else            v = mid > lo ? ((raw - mid) * 32768) / (mid - lo) : 0;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        if (c.deadband) {
            int32_t db = (int32_t)c.deadband * 32767 / 100;
            if (v > -db && v < db) v = 0;
            else if (v > 0) v = (v - db) * 32767 / (32767 - db);
            else            v = (v + db) * 32768 / (32768 - db);
        }
        if (c.invert) v = (v == -32768) ? 32767 : -v;
        return (int16_t)v;
    }

    int16_t  value(uint8_t i) const { return i < PANEL_SLOTS ? _val[i] : 0; }     // feldolgozott
    int16_t  raw(uint8_t i)   const { return i < PANEL_SLOTS ? _raw[i] : 0; }     // ADC 0..4095 (ADS 0..32767) vagy a láb szintje
    uint32_t buttons()        const { return _btn; }                               // bit i = lenyomva (pergésmentesítve)
    bool     toggle(uint8_t i) const { return i < PANEL_BTNS && _tgl[i]; }

private:
    void debounce(uint8_t i, bool pressed, uint32_t now) {
        if (pressed == (bool)((_btn >> i) & 1u) || (int32_t)(now - _lock[i]) < 0) return;
        if (pressed) _btn |= 1UL << i; else _btn &= ~(1UL << i);
        _lock[i] = now + DEBOUNCE_MS;
    }
    PanelPinCfg _applied[PANEL_SLOTS];
    bool        _have = false;
    uint8_t     _adsMask = 0;
    int32_t     _filt[PANEL_IO_PINS] = { -1, -1, -1, -1, -1, -1, -1 };
    int16_t     _raw[PANEL_SLOTS] = {}, _val[PANEL_SLOTS] = {};
    uint32_t    _lock[PANEL_BTNS] = {};
    uint32_t    _btn = 0, _prev = 0;
    bool        _tgl[PANEL_BTNS] = {};
};

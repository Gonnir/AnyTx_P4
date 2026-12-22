#pragma once
#include <Arduino.h>
#include <stdarg.h>
#include "hal.h"
#include "config.h"
#include "config_manager.h"
#include "profiles.h"
#include "crsf.h"
#include "engine.h"
#include "voice.h"
#include "reboot_guard.h"
#include "home_files.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  AnyTxCompanion - serial settings link
//
//  Talks to AnyTxCompanion.html (Web Serial) through a USB-serial adapter
//  wired where the ELRS module normally goes:
//
//      adapter RX  <-  GP0 (board TX)        adapter TX  ->  GP1 (board RX)
//      adapter GND  -  GND                    3.3 V logic ONLY, 420000 baud
//
//  Disconnect the ELRS module first. Nothing changes while the page is not
//  connected: the CRSF engine just passes every received byte through the
//  tap below and the handshake is "HELLO\n". Once seen, the CRSF engine
//  steps aside (no RC frames, plain polarity, TX driven) until the page says
//  BYE, goes quiet for IDLE_MS, or the board is restarted.
//
//  WI-FI (második szállítás): ugyanez a szöveges protokoll megy a panel Wi-Fi-jén át is. A panel egy WebSocket-et
//  köt a link MSG_TUNNEL üzenetére, az RP-n egy MÁSODIK Companion példány (nem kizárólagos) olvassa. Ez nem lép félre
//  a CRSF-motorral: az RC-kimenet végig megy, a munkamenet nem tilt semmit. Az első beérkező bájttal indul, 12 s
//  csend után elengedi magát. A HELLO-hoz nem kell sem tap, sem adapter.
//
//  PROTOCOL  (text, one command per line, replies end with OK or ERR <why>)
//      HELLO                      OK AnyTxCompanion 1
//      PING | BYE | REBOOT
//      GET                        k=v lines: every global + live profile value
//      SET k=v                    change one live value (RAM only)
//      APPLY                      apply side effects + write settings to flash
//      PSAVE                      live values -> the active profile
//      PLIST                      "P vvvv pppp name" per profile, "A vvvv pppp"
//      PGET vvvv pppp             name=... + the profile's k=v lines
//      PBEGIN vvvv pppp name      start staging a profile (defaults)
//      PSET k=v                   edit the staged profile
//      PEND                       write the staged profile to flash
//      PLOAD vvvv pppp | PDEL vvvv pppp | PREN vvvv pppp name
//      HGET DEF|vvvv pppp         a kezdőképernyő-elrendezés ("h=<hex>" sorok) vagy "none" (a profilnak nincs sajátja)
//      HBEGIN DEF|vvvv pppp       elrendezés feltöltése: HDATA <hex> (darabokban), majd HEND (ellenőriz, ír)
//      HDEL vvvv pppp             a profil saját elrendezésének törlése (az alapot használja)
//      LIVE 0|1                   stream "L ch0,..ch15" (CRSF units) at 10 Hz, plus
//                                 "LP raw0,..raw10,btnmask,ads" (panel I/O: ADC / pin level, pressed buttons, ADS1115 address or 0/1)
//  vvvv/pppp are hex. Key/value schema: see dumpView()/dumpGlobal() below.
// ═══════════════════════════════════════════════════════════════════════════════

#define COMPANION_PROTO   1
#define COMPANION_IDLE_MS 12000

// Everything that belongs to a profile, as pointers, so the very same
// dump/set code serves the live settings and a staged/loaded profile.
struct CompView {
    ChannelConfig*   ch;
    AxisCal*         cal;
    uint8_t*         mid;
    SpecialFunction* sf;
    TimerDef*        tm;
    bool*            tmc;
    uint16_t*        tso;
    bool*            pio;     // a profil használja-e a panel lábait
    uint8_t*         pout;    // a profil kimenete (0 alap, 1 CRSF, 2 PPM, 3 USB joystick)
    ChannelRate2*    r2;      // dual rate: a csatornák második rate-készlete
    ChannelOut*      co;      // szervó: végkitérés, subtrim, lassítás
    WireTAlarm*      ta;      // telemetria-riasztások
    WireLogic*       ls;      // logikai kapcsolók
    WireMixLine*     mx;      // szabad keverősorok
};

// A szöveges csatorna elvont felülete: a CRSF-UART (USB-soros adapter) vagy a panel tunnelje.
struct CompIO {
    virtual int  available() = 0;
    virtual int  read() = 0;
    virtual void write(const uint8_t* d, size_t n) = 0;
    virtual void flush() = 0;
    virtual ~CompIO() {}
};
struct SerialCompIO : CompIO {
    CrsfPort* s;
    explicit SerialCompIO(CrsfPort* ser) : s(ser) {}
    int  available() override { return s->available(); }
    int  read() override { return s->read(); }
    void write(const uint8_t* d, size_t n) override { s->write(d, n); }
    void flush() override { s->flush(); }
};
struct TunnelCompIO : CompIO {
    LinkServer* l;
    explicit TunnelCompIO(LinkServer* lk) : l(lk) {}
    int  available() override { return l->tunnelAvailable(); }
    int  read() override { return l->tunnelRead(); }
    void write(const uint8_t* d, size_t n) override { l->tunnelWrite(d, n); }
    void flush() override { l->tunnelFlush(); }
};

static volatile bool g_comp_hello = false;

// Spots "HELLO\n" in the raw byte stream the CRSF engine reads.
static void companionTap(uint8_t b) {
    static const char pat[] = "HELLO\n";
    static uint8_t idx = 0;
    if (b == (uint8_t)pat[idx]) { if (++idx == 6) { idx = 0; g_comp_hello = true; } }
    else idx = (b == (uint8_t)pat[0]) ? 1 : 0;
}

class Companion {
public:
    // exclusive = a CRSF-UART-on futó munkamenet (átveszi a vonalat, leállítja az RC-t); a tunnel példány nem kizárólagos.
    // changed: egy mentő/profilparancs után hívódik (a panel ettől olvas újra mindent).
    void begin(CompIO* io, ConfigManager* cfg, ProfileStore* prof, CRSFEngine* crsf,
               Engine* ui, VoiceSink* voice, const uint16_t* live_ch, bool exclusive, void (*changed)() = nullptr) {
        _s = io; _cfg = cfg; _prof = prof; _crsf = crsf; _ui = ui; _voice = voice; _ch = live_ch;
        _excl = exclusive; _changed = changed;
        if (_excl) _crsf->setRxTap(companionTap);
    }

    bool active() const { return _active; }
    // A panel I/O élő értékei a LIVE folyamhoz (a motor tölti minden ciklusban)
    void setPanelLive(const int16_t* raw, const uint16_t* btn, const uint8_t* ads) { _praw = raw; _pbtn = btn; _pads = ads; }

    // Call every loop() while the output mode is CRSF.
    void service() {
        if (!_active) {
            if (_excl) { if (g_comp_hello) { g_comp_hello = false; start(); } return; }
            if (!_s->available()) return;                       // tunnel: az első bájt nyitja a munkamenetet
            _active = true; _live = false; _n = 0; _overflow = false; _staging = false; _last_rx = millis();
        }
        while (_s->available()) {
            int c = _s->read();
            _last_rx = millis();
            if (c == '\r') continue;
            if (c == '\n') {
                _line[_n] = 0;
                if (!_overflow && _n) handle(_line);
                _n = 0; _overflow = false;
                if (!_active) return;
            } else if (_n < sizeof(_line) - 1) _line[_n++] = (char)c;
            else _overflow = true;
        }
        if (_live && millis() - _last_live >= 100) {
            _last_live = millis();
            char b[140]; int k = snprintf(b, sizeof(b), "L ");
            for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++)
                k += snprintf(b + k, sizeof(b) - k, i ? ",%u" : "%u", _ch[i]);
            line("%s", b);
            if (_praw && _pbtn) {
                k = snprintf(b, sizeof(b), "LP ");
                for (uint8_t i = 0; i < PANEL_SLOTS; i++) k += snprintf(b + k, sizeof(b) - k, "%d,", _praw[i]);
                snprintf(b + k, sizeof(b) - k, "%u,%u", (unsigned)*_pbtn, (unsigned)(_pads ? *_pads : 0));
                line("%s", b);
            }
        }
        if (millis() - _last_rx > COMPANION_IDLE_MS) stop();
    }

private:
    CompIO*         _s = nullptr;
    bool            _excl = true;
    void          (*_changed)() = nullptr;
    ConfigManager*  _cfg = nullptr;
    ProfileStore*   _prof = nullptr;
    CRSFEngine*     _crsf = nullptr;
    Engine*         _ui = nullptr;
    VoiceSink*      _voice = nullptr;
    const uint16_t* _ch = nullptr;
    const int16_t*  _praw = nullptr;
    const uint16_t* _pbtn = nullptr;
    const uint8_t*  _pads = nullptr;

    bool     _active = false, _live = false, _overflow = false;
    uint32_t _last_rx = 0, _last_live = 0;
    char     _line[160];
    uint8_t  _hbuf[sizeof(HomeLayout) + 64];      // HGET / HBEGIN..HEND munkapuffere
    size_t   _hn = 0; uint16_t _hvid = 0, _hpid = 0; bool _hdef = false, _hstage = false;
    uint8_t  _n = 0;

    // Staged / loaded profile (one at a time).
    ChannelConfig   _pch[CRSF_NUM_CHANNELS];
    AxisCal         _pcal[MAX_INPUT_AXES];
    uint8_t         _pmid = 0;
    SpecialFunction _psf[MAX_SPECIAL_FUNCS];
    TimerDef        _ptm[MAX_TIMERS];
    bool            _ptmc[MAX_TIMERS] = { true, true, true, true };
    uint16_t        _ptso = 0;
    bool            _ppio = false;
    uint8_t         _pout = 0;
    ChannelRate2    _pr2[CRSF_NUM_CHANNELS];
    ChannelOut      _pco[CRSF_NUM_CHANNELS];
    WireTAlarm      _pta[TELEM_MAX_ALARMS];
    WireLogic       _pls[LS_MAX];
    WireMixLine     _pmx[MIXL_MAX];
    char            _pname[PROFILE_NAME_LEN] = {};
    uint16_t        _pvid = 0, _ppid = 0;
    bool            _staging = false;

    // ── session ─────────────────────────────────────────────────────────────
    void start() {
        if (_excl) _crsf->beginSession();
        _active = true; _live = false; _n = 0; _overflow = false; _staging = false;
        _last_rx = millis();
        line("OK AnyTxCompanion %d", COMPANION_PROTO);
    }
    void stop() {
        _live = false; _staging = false;
        _active = false;
        if (_excl) _crsf->endSession();
    }

    // ── output ──────────────────────────────────────────────────────────────
    void line(const char* fmt, ...) {
        char b[200];
        va_list ap; va_start(ap, fmt);
        int k = vsnprintf(b, sizeof(b) - 1, fmt, ap);
        va_end(ap);
        if (k < 0) return;
        if (k > (int)sizeof(b) - 2) k = sizeof(b) - 2;
        b[k++] = '\n';
        _s->write((const uint8_t*)b, k);
        hal_wdt_feed();        // a long dump must not trip the 5 s watchdog
    }
    void changed()               { if (_changed) _changed(); }          // a panel újraolvas mindent
    bool ok()                    { line("OK");        return true; }
    bool err(const char* why)    { line("ERR %s", why); return false; }

    // ── parsing helpers ─────────────────────────────────────────────────────
    static long cl(long x, long lo, long hi) { return x < lo ? lo : (x > hi ? hi : x); }

    // Comma-separated integers. Returns the count, or -1 on malformed input.
    static int parseList(const char* s, long* v, int max) {
        int n = 0;
        while (*s && n < max) {
            char* e; v[n] = strtol(s, &e, 10);
            if (e == s) return -1;
            n++; s = e;
            if (*s == ',') s++; else if (*s) return -1;
        }
        return *s ? -1 : n;
    }

    static void cleanName(char* dst, const char* src) {
        size_t k = 0;
        while (*src == ' ') src++;
        for (; *src && k < PROFILE_NAME_LEN - 1; src++)
            if (*src >= 32 && *src < 127 && *src != '=') dst[k++] = *src;
        while (k && dst[k - 1] == ' ') k--;
        dst[k] = 0;
    }

    CompView liveView() {
        AppConfig& c = _cfg->cfg;
        return { c.channels, c.cal, &c.model_id, c.sf, c.timers, c.timer_minute_call, &c.trim_sound_off, &c.panel_io_on, &c.profile_out, c.rate2, c.chout, c.talarm, c.ls, c.mixl };
    }
    CompView stageView() { return { _pch, _pcal, &_pmid, _psf, _ptm, _ptmc, &_ptso, &_ppio, &_pout, _pr2, _pco, _pta, _pls, _pmx }; }

    void stageDefaults() {
        ConfigManager::setChannelDefaults(_pch, _cfg->cfg.mode);
        for (auto& a : _pcal) a = AxisCal{};
        for (auto& s : _psf)  s = SpecialFunction{};
        for (auto& r : _pr2)  r = ChannelRate2{};
        for (auto& o : _pco)  o = ChannelOut{};
        for (auto& a : _pta)  a = WireTAlarm{};
        for (auto& l : _pls)  l = WireLogic{};
        for (auto& x : _pmx)  x = WireMixLine{};
        for (uint8_t i = 0; i < MAX_TIMERS; i++) { _ptm[i] = TimerDef{}; _ptmc[i] = true; }
        _pmid = 0; _ptso = 0; _ppio = false; _pout = 0;
    }

    // ── key/value schema: per-profile part ──────────────────────────────────
    void dumpView(const CompView& v) {
        line("mid=%u", *v.mid);
        line("tso=%u", *v.tso);
        line("pio=%d", *v.pio ? 1 : 0);
        line("pout=%u", *v.pout);
        for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) {
            const ChannelConfig& c = v.ch[i];
            line("ch.%u=%d,%d,%d,%d,%d,%d,%d,%u,%u,%u", i, (int)c.base, c.expo, c.curve_on,
                 c.weight, c.trim, (int)c.fs_mode, c.fs_value, c.trim_up, c.trim_dn, c.trim_step);
            line("ch.%u.cv=%d,%d,%d,%d,%d", i, c.curve[0], c.curve[1], c.curve[2], c.curve[3], c.curve[4]);
            for (uint8_t k = 0; k < MAX_MIX_SOURCES; k++) {
                const MixSource& m = c.src[k];
                line("ch.%u.s%u=%d,%u,%d,%d,%d", i, k, (int)m.type, m.index, m.weight,
                     (int)m.target, (int)m.btn_mode);
            }
            const ChannelRate2& r = v.r2[i];          // dual rate: be, súly, expo, görbe be; a második görbe
            line("ch.%u.dr=%d,%d,%d,%d", i, r.on ? 1 : 0, r.weight, r.expo, r.curve_on ? 1 : 0);
            line("ch.%u.dcv=%d,%d,%d,%d,%d", i, r.curve[0], r.curve[1], r.curve[2], r.curve[3], r.curve[4]);
            const ChannelOut& o = v.co[i];            // szervó: min, max, subtrim (tized %), lassítás fel / le (tized mp)
            line("ch.%u.out=%d,%d,%d,%d,%d", i, o.min, o.max, o.subtrim, o.slow_up, o.slow_dn);
        }
        for (uint8_t i = 0; i < MAX_INPUT_AXES; i++) {
            const AxisCal& a = v.cal[i];
            line("cal.%u=%d,%d,%d,%u", i, a.min, a.center, a.max, a.deadband);
        }
        for (uint8_t i = 0; i < MAX_SPECIAL_FUNCS; i++) {
            const SpecialFunction& f = v.sf[i];
            line("sf.%u=%d,%d,%u,%d,%d,%d,%u,%d,%u,%u,%u,%u,%u", i, (int)f.type, (int)f.trig_type,
                 f.trig_index, f.trig_threshold, f.trig_rising, f.fire_active, f.override_ch,
                 f.override_pct, f.sound_track, f.timer_idx, f.timer_set_s, f.vol_min, f.vol_max);
        }
        for (uint8_t i = 0; i < TELEM_MAX_ALARMS; i++) {     // telemetria-riasztás: szenzor, fölé (1) / alá (0), küszöb (fix tizedes), hang (0 = csipogás)
            const WireTAlarm& t = v.ta[i];
            line("ta.%u=%u,%u,%ld,%u", i, t.sensor, t.above, (long)t.value, t.track);
        }
        for (uint8_t i = 0; i < LS_MAX; i++) {               // logikai kapcsoló: függvény, a, b, tagadás, ÉS, x, x2, késleltetés, időtartam
            const WireLogic& l = v.ls[i];
            line("ls.%u=%u,%u,%u,%u,%u,%u,%u,%u,%ld,%d,%u,%u", i, l.func, l.a_type, l.a_idx, l.b_type, l.b_idx, l.neg,
                 l.and_type, l.and_idx, (long)l.x, (int)l.x2, l.delay, l.duration);
        }
        for (uint8_t i = 0; i < MIXL_MAX; i++) {             // keverősor: cél, forrás, súly, eltolás, kapcsoló, jelzők
            const WireMixLine& m = v.mx[i];
            line("mx.%u=%u,%u,%u,%d,%d,%u,%u,%u", i, m.dest, m.src_type, m.src_idx, m.weight, m.offset, m.sw_type, m.sw_idx, m.flags);
        }
        for (uint8_t i = 0; i < MAX_TIMERS; i++)
            line("tm.%u=%d,%d,%u,%d", i, v.tm[i].enabled, (int)v.tm[i].kind, v.tm[i].start_s, v.tmc[i]);
    }

    bool setView(const CompView& v, const char* key, const char* val) {
        long a[16];
        if (!strcmp(key, "mid")) { if (parseList(val, a, 1) != 1) return false; *v.mid = cl(a[0], 0, 255); return true; }
        if (!strcmp(key, "pio")) { if (parseList(val, a, 1) != 1) return false; *v.pio = a[0] == 1; return true; }   // csak az 1 "be": a régi mentések szemétértéke (pl. 245) ki, mint a fájlból töltéskor
        if (!strcmp(key, "pout")) { if (parseList(val, a, 1) != 1 || a[0] < 0 || a[0] > 3) return false; *v.pout = (uint8_t)a[0]; return true; }
        if (!strcmp(key, "tso")) { if (parseList(val, a, 1) != 1) return false; *v.tso = (uint16_t)(a[0] & 0xFFFF); return true; }

        if (!strncmp(key, "ch.", 3)) {
            char* e; long i = strtol(key + 3, &e, 10);
            if (e == key + 3 || i < 0 || i >= CRSF_NUM_CHANNELS) return false;
            ChannelConfig& c = v.ch[i];
            if (*e == 0) {
                if (parseList(val, a, 10) != 10) return false;
                c.base = (MixTarget)cl(a[0], 0, 2);   c.expo = cl(a[1], -100, 100);
                c.curve_on = a[2] != 0;               c.weight = cl(a[3], -125, 125);
                c.trim = cl(a[4], -100, 100);         c.fs_mode = (FailsafeMode)cl(a[5], 0, 1);
                c.fs_value = cl(a[6], -100, 100);
                c.trim_up = (a[7] >= 0 && a[7] <= 0xFF && trimCodeValid((uint8_t)a[7])) ? (uint8_t)a[7] : TRIM_BTN_NONE;
                c.trim_dn = (a[8] >= 0 && a[8] <= 0xFF && trimCodeValid((uint8_t)a[8])) ? (uint8_t)a[8] : TRIM_BTN_NONE;
                c.trim_step = cl(a[9], 1, 25);
                return true;
            }
            if (!strcmp(e, ".dr")) {
                if (parseList(val, a, 4) != 4) return false;
                ChannelRate2& r = v.r2[i];
                r.on = a[0] == 1; r.weight = cl(a[1], -125, 125); r.expo = cl(a[2], -100, 100); r.curve_on = a[3] == 1;
                return true;
            }
            if (!strcmp(e, ".out")) {
                if (parseList(val, a, 5) != 5) return false;
                ChannelOut& o = v.co[i];
                o.min = cl(a[0], -100, 0); o.max = cl(a[1], 0, 100); o.subtrim = (int16_t)cl(a[2], -500, 500);
                o.slow_up = (uint8_t)cl(a[3], 0, 100); o.slow_dn = (uint8_t)cl(a[4], 0, 100);
                return true;
            }
            if (!strcmp(e, ".dcv")) {
                if (parseList(val, a, 5) != 5) return false;
                for (uint8_t k = 0; k < 5; k++) v.r2[i].curve[k] = cl(a[k], -100, 100);
                return true;
            }
            if (!strcmp(e, ".cv")) {
                if (parseList(val, a, 5) != 5) return false;
                for (uint8_t k = 0; k < 5; k++) c.curve[k] = cl(a[k], -100, 100);
                return true;
            }
            if (e[0] == '.' && e[1] == 's' && e[2] >= '0' && e[2] < '0' + MAX_MIX_SOURCES && !e[3]) {
                if (parseList(val, a, 5) != 5) return false;
                MixSource& m = c.src[e[2] - '0'];
                m.type = (SourceType)cl(a[0], 0, 8);  m.index = cl(a[1], 0, 31);
                if (!mixSourceValid((uint8_t)m.type, m.index)) { m.type = SourceType::NONE; m.index = 0; }
                m.weight = cl(a[2], -100, 100);       m.target = (MixTarget)cl(a[3], 0, 2);
                m.btn_mode = (ButtonMode)cl(a[4], 0, 1);
                return true;
            }
            return false;
        }
        if (!strncmp(key, "cal.", 4)) {
            long i = atol(key + 4);
            if (i < 0 || i >= MAX_INPUT_AXES || parseList(val, a, 4) != 4) return false;
            v.cal[i].min = cl(a[0], -32768, 32767);  v.cal[i].center = cl(a[1], -32768, 32767);
            v.cal[i].max = cl(a[2], -32768, 32767);  v.cal[i].deadband = cl(a[3], 0, 25);
            return true;
        }
        if (!strncmp(key, "sf.", 3)) {
            long i = atol(key + 3);
            if (i < 0 || i >= MAX_SPECIAL_FUNCS || parseList(val, a, 13) != 13) return false;
            SpecialFunction& f = v.sf[i];
            f.type = (SFType)cl(a[0], 0, (long)SFType::_COUNT - 1);
            f.trig_type = (SourceType)cl(a[1], 0, 8);   f.trig_index = cl(a[2], 0, 31);
            if (f.trig_type == SourceType::VAXIS || !panelSrcIndexOk(f.trig_type, f.trig_index) || (f.trig_type == SourceType::LOGIC && f.trig_index >= LS_MAX))
                { f.trig_type = SourceType::NONE; f.trig_index = 0; }
            f.trig_threshold = cl(a[3], -32768, 32767); f.trig_rising = a[4] != 0;
            f.fire_active = a[5] != 0;                  f.override_ch = cl(a[6], 0, f.type == SFType::DUAL_RATE ? SF_DR_ALL : f.type == SFType::SAY_VALUE ? TS_COUNT - 1 : CRSF_NUM_CHANNELS - 1);
            f.override_pct = cl(a[7], -100, 100);       f.sound_track = cl(a[8], 0, 3000);
            f.timer_idx = cl(a[9], 0, MAX_TIMERS - 1);  f.timer_set_s = cl(a[10], 0, 5999);
            f.vol_min = cl(a[11], 0, 30);               f.vol_max = cl(a[12], 0, 30);
            if (f.type == SFType::SAY_VALUE && (f.override_ch == TS_NONE || !TELEM_SENSORS[f.override_ch].numeric || f.timer_set_s > 600)) return false;
            return true;
        }
        if (!strncmp(key, "ta.", 3)) {
            long i = atol(key + 3);
            if (i < 0 || i >= TELEM_MAX_ALARMS || parseList(val, a, 4) != 4) return false;
            WireTAlarm t; t.sensor = (uint8_t)cl(a[0], 0, TS_COUNT - 1); t.above = a[1] != 0; t.value = (int32_t)a[2]; t.track = (uint16_t)cl(a[3], 0, 3000);
            if (!talarm_valid(t)) return false;
            v.ta[i] = t;
            return true;
        }
        if (!strncmp(key, "mx.", 3)) {
            long i = atol(key + 3);
            if (i < 0 || i >= MIXL_MAX || parseList(val, a, 8) != 8) return false;
            WireMixLine m{};
            m.dest = (uint8_t)cl(a[0], 0, 255); m.src_type = (uint8_t)cl(a[1], 0, 255); m.src_idx = (uint8_t)cl(a[2], 0, 255);
            m.weight = (int8_t)cl(a[3], -128, 127); m.offset = (int8_t)cl(a[4], -128, 127);
            m.sw_type = (uint8_t)cl(a[5], 0, 255); m.sw_idx = (uint8_t)cl(a[6], 0, 255); m.flags = (uint8_t)cl(a[7], 0, 255);
            if (!mixl_valid(m)) return false;
            if (m.src_type == LSO_NONE) m = WireMixLine{};
            v.mx[i] = m;
            return true;
        }
        if (!strncmp(key, "ls.", 3)) {
            long i = atol(key + 3);
            if (i < 0 || i >= LS_MAX || parseList(val, a, 12) != 12) return false;
            WireLogic l{};
            l.func = (uint8_t)cl(a[0], 0, 255); l.a_type = (uint8_t)cl(a[1], 0, 255); l.a_idx = (uint8_t)cl(a[2], 0, 255);
            l.b_type = (uint8_t)cl(a[3], 0, 255); l.b_idx = (uint8_t)cl(a[4], 0, 255); l.neg = (uint8_t)cl(a[5], 0, 255);
            l.and_type = (uint8_t)cl(a[6], 0, 255); l.and_idx = (uint8_t)cl(a[7], 0, 255);
            l.x = (int32_t)cl(a[8], -1000000, 1000000); l.x2 = (int16_t)cl(a[9], -32768, 32767);
            l.delay = (uint8_t)cl(a[10], 0, 250); l.duration = (uint8_t)cl(a[11], 0, 250);
            if (!ls_valid(l)) return false;
            v.ls[i] = l;
            return true;
        }
        if (!strncmp(key, "tm.", 3)) {
            long i = atol(key + 3);
            if (i < 0 || i >= MAX_TIMERS || parseList(val, a, 4) != 4) return false;
            v.tm[i].enabled = a[0] != 0;  v.tm[i].kind = (TimerKind)cl(a[1], 0, 1);
            v.tm[i].start_s = cl(a[2], 0, 5999);  v.tmc[i] = a[3] != 0;
            return true;
        }
        return false;
    }

    // ── key/value schema: global part ───────────────────────────────────────
    void dumpGlobal() {
        const AppConfig& c = _cfg->cfg;
        line("mode=%d", (int)c.mode);
        line("out=%d", (int)c.out_mode);
        line("inv=%d", c.crsf_invert);
        line("hd=%d", c.crsf_half_duplex);
        line("single=%d", c.crsf_single_pin);
        line("autopol=%d", c.crsf_auto_pol);
        line("hidport=%u", c.hid_port);
        line("raw=%d", c.force_raw_hid);
        line("stall=%d", c.stall_recovery);
        line("ppm=%u,%u,%u,%d", c.ppm.channels, c.ppm.frame_us, c.ppm.pulse_us, c.ppm.invert);
        line("thr=%d,%u", c.thr_check, c.thr_ch);
        line("loss=%d,%u", (int)c.loss_action, c.loss_grace_ms);
        line("snd=%d,%u", c.sound.enabled, c.sound.volume);
        { char b[120]; int k = 0;
          for (uint8_t i = 0; i < SOUND_EVENT_COUNT; i++)
              k += snprintf(b + k, sizeof(b) - k, i ? ",%u" : "%u", c.sound.event_track[i]);
          line("snd.ev=%s", b); }
        for (uint8_t i = 0; i < MAX_SOUND_TRIGGERS; i++) {
            const SoundTrigger& t = c.sound.triggers[i];
            line("snd.tg.%u=%d,%u,%d,%d,%u", i, (int)t.type, t.index, t.threshold, t.rising, t.track);
        }
        line("inact=%d,%u", c.inactivity.enabled, c.inactivity.minutes);
        for (uint8_t i = 0; i < PANEL_SLOTS; i++) {            // pin.N=gpio|ADS-csatorna,funkció,invert,min,közép,max,holtsáv,fajta (0 digitális, 1 analóg is, 2 ADS1115)
            const PanelPinCfg& p = panelSlotCfg(c, i);
            line("pin.%u=%d,%d,%d,%d,%d,%d,%u,%d", i, panelSlotIsAds(i) ? i - PANEL_IO_PINS : PANEL_IO_GPIO[i], (int)p.func, p.invert, p.min, p.center, p.max,
                 p.deadband, panelSlotIsAds(i) ? 2 : (panelPinAnalog(i) ? 1 : 0));
        }
    }

    bool setGlobal(const char* key, const char* val) {
        AppConfig& c = _cfg->cfg;
        long a[SOUND_EVENT_COUNT]; int n;
        auto one = [&](long lo, long hi, long& out) { if (parseList(val, a, 1) != 1) return false; out = cl(a[0], lo, hi); return true; };
        long x;
        if (!strcmp(key, "mode"))    { if (!one(0, (long)DeviceMode::_COUNT - 1, x)) return false; c.mode = (DeviceMode)x; return true; }
        if (!strcmp(key, "out"))     { if (!one(0, 3, x)) return false; c.out_mode = (OutputMode)x; return true; }
        if (!strcmp(key, "inv"))     { if (!one(0, 1, x)) return false; c.crsf_invert = x; return true; }
        if (!strcmp(key, "hd"))      { if (!one(0, 1, x)) return false; c.crsf_half_duplex = x; return true; }
        if (!strcmp(key, "single"))  { if (!one(0, 1, x)) return false; c.crsf_single_pin = x; return true; }
        if (!strcmp(key, "autopol")) { if (!one(0, 1, x)) return false; c.crsf_auto_pol = x; return true; }
        if (!strcmp(key, "hidport")) { if (!one(0, 1, x)) return false; c.hid_port = x; return true; }
        if (!strcmp(key, "raw"))     { if (!one(0, 1, x)) return false; c.force_raw_hid = x; return true; }
        if (!strcmp(key, "stall"))   { if (!one(0, 1, x)) return false; c.stall_recovery = x; return true; }
        if (!strcmp(key, "ppm"))     { if (parseList(val, a, 4) != 4) return false;
            c.ppm.channels = cl(a[0], 2, PPM_OUT_MAX_CH);  c.ppm.frame_us = cl(a[1], 5000, 40000);
            c.ppm.pulse_us = cl(a[2], 100, 1000);          c.ppm.invert = a[3] != 0; return true; }
        if (!strcmp(key, "thr"))     { if (parseList(val, a, 2) != 2) return false;
            c.thr_check = a[0] != 0; c.thr_ch = cl(a[1], 0, CRSF_NUM_CHANNELS - 1); return true; }
        if (!strcmp(key, "loss"))    { if (parseList(val, a, 2) != 2) return false;
            c.loss_action = (LinkLossAction)cl(a[0], 0, 1); c.loss_grace_ms = cl(a[1], 0, 5000); return true; }
        if (!strcmp(key, "snd"))     { if (parseList(val, a, 2) != 2) return false;
            c.sound.enabled = a[0] != 0; c.sound.volume = cl(a[1], 0, 30); return true; }
        if (!strcmp(key, "snd.ev"))  { if (parseList(val, a, SOUND_EVENT_COUNT) != SOUND_EVENT_COUNT) return false;
            for (uint8_t i = 0; i < SOUND_EVENT_COUNT; i++) c.sound.event_track[i] = cl(a[i], 0, 3000); return true; }
        if (!strncmp(key, "snd.tg.", 7)) {
            long i = atol(key + 7);
            if (i < 0 || i >= MAX_SOUND_TRIGGERS || parseList(val, a, 5) != 5) return false;
            SoundTrigger& t = c.sound.triggers[i];
            t.type = (SourceType)cl(a[0], 0, 8); t.index = cl(a[1], 0, 31);
            if (t.type == SourceType::CHANNEL || t.type == SourceType::VAXIS || !panelSrcIndexOk(t.type, t.index) || (t.type == SourceType::LOGIC && t.index >= LS_MAX))
                { t.type = SourceType::NONE; t.index = 0; }
            t.threshold = cl(a[2], -32768, 32767); t.rising = a[3] != 0; t.track = cl(a[4], 0, 3000);
            return true;
        }
        if (!strncmp(key, "pin.", 4)) {                         // pin.N=funkció,invert,min,közép,max,holtsáv  (vagy a GET 8 elemes alakja)
            long i = atol(key + 4), b[8]; int n = parseList(val, b, 8);
            if (i < 0 || i >= PANEL_SLOTS || (n != 6 && n != 8)) return false;
            const long* q = n == 8 ? b + 1 : b;                  // 8 elem: gpio, ..., fajta (csak tájékoztató)
            int32_t rm = panelRawMax((uint8_t)i);
            PanelPinCfg p; p.func = (PanelFunc)cl(q[0], 0, 2); p.invert = q[1] != 0;
            p.min = cl(q[2], 0, rm); p.center = cl(q[3], 0, rm); p.max = cl(q[4], 0, rm); p.deadband = cl(q[5], 0, 25);
            if (p.func == PanelFunc::AXIS && !panelPinAnalog(i)) return false;
            if (p.func == PanelFunc::BUTTON && !panelSlotCanButton(i)) return false;
            ConfigManager::sanitisePin(p, (uint8_t)i);
            panelSlotCfg(c, (uint8_t)i) = p; return true;
        }
        if (!strcmp(key, "inact"))   { if (parseList(val, a, 2) != 2) return false;
            c.inactivity.enabled = a[0] != 0; c.inactivity.minutes = cl(a[1], 1, 99); return true; }
        (void)n;
        return false;
    }

    // ── commands ────────────────────────────────────────────────────────────
    static bool parseId(const char* s, uint16_t& vid, uint16_t& pid, const char** rest) {
        char* e;
        unsigned long a = strtoul(s, &e, 16);          if (e == s) return false;
        const char* t = e; unsigned long b = strtoul(t, &e, 16); if (e == t) return false;
        if (a > 0xFFFF || b > 0xFFFF) return false;
        vid = a; pid = b; if (rest) *rest = e;
        return true;
    }

    void handle(char* l) {
        char* arg = strchr(l, ' ');
        if (arg) { *arg++ = 0; while (*arg == ' ') arg++; } else arg = (char*)"";
        const char* cmd = l;
        uint16_t vid, pid; const char* rest;

        if (!strcmp(cmd, "HELLO"))  { line("OK AnyTxCompanion %d", COMPANION_PROTO); return; }
        if (!strcmp(cmd, "PING"))   { ok(); return; }
        if (!strcmp(cmd, "BYE"))    { ok(); stop(); return; }
        if (!strcmp(cmd, "LIVE"))   { _live = (*arg == '1'); ok(); return; }
        if (!strcmp(cmd, "REBOOT")) {
            ok(); _s->flush(); _cfg->save(); delay(100); anytxRebootDeliberate(); return;
        }

        if (!strcmp(cmd, "GET")) {
            dumpGlobal(); dumpView(liveView()); ok(); return;
        }
        if (!strcmp(cmd, "SET")) {
            char* eq = strchr(arg, '=');
            if (!eq) { err("format"); return; }
            *eq = 0;
            if (setGlobal(arg, eq + 1) || setView(liveView(), arg, eq + 1)) { _cfg->markDirty(); ok(); }
            else err("bad key or value");
            return;
        }
        if (!strcmp(cmd, "APPLY")) {
            if (_voice) { _voice->setEnabled(_cfg->cfg.sound.enabled); _voice->setVolume(_cfg->cfg.sound.volume); }
            _ui->resetTimers();
            if (_cfg->save()) { ok(); changed(); } else err("storage write failed (SD card / flash)");
            return;
        }
        if (!strcmp(cmd, "PSAVE")) {
            if (_ui->companionSaveActive()) { ok(); changed(); } else err("no active profile");
            return;
        }

        // ── profiles ────────────────────────────────────────────────────────
        if (!_prof || !_prof->available()) { err("no filesystem"); return; }

        if (!strcmp(cmd, "PLIST")) {
            ProfileInfo pl[MAX_PROFILES];
            uint8_t cnt = _prof->list(pl, MAX_PROFILES);
            for (uint8_t i = 0; i < cnt; i++) line("P %04X %04X %s", pl[i].vid, pl[i].pid, pl[i].name);
            if (_ui->activeProfile(vid, pid)) line("A %04X %04X", vid, pid);
            ok(); return;
        }
        if (!strcmp(cmd, "PGET")) {
            if (!parseId(arg, vid, pid, nullptr)) { err("format"); return; }
            stageDefaults(); _pname[0] = 0;
            if (!_prof->load(vid, pid, _pch, _pcal, &_pmid, _pname, sizeof(_pname), _psf, _ptm, _ptmc, &_ptso, &_ppio, &_pout, _pr2, _pco, _pta, _pls, _pmx))
                { err("not found"); return; }
            line("name=%s", _pname);
            dumpView(stageView()); ok(); return;
        }
        if (!strcmp(cmd, "PBEGIN")) {
            if (!parseId(arg, vid, pid, &rest)) { err("format"); return; }
            ProfileInfo pl[MAX_PROFILES];
            uint8_t cnt = _prof->list(pl, MAX_PROFILES);
            if (!_prof->exists(vid, pid) && cnt >= MAX_PROFILES) { err("profile store full"); return; }
            stageDefaults();
            cleanName(_pname, rest);
            if (!_pname[0]) snprintf(_pname, sizeof(_pname), "%04X:%04X", vid, pid);
            _pvid = vid; _ppid = pid; _staging = true;
            ok(); return;
        }
        if (!strcmp(cmd, "PSET")) {
            if (!_staging) { err("no PBEGIN"); return; }
            char* eq = strchr(arg, '=');
            if (!eq) { err("format"); return; }
            *eq = 0;
            if (setView(stageView(), arg, eq + 1)) ok(); else err("bad key or value");
            return;
        }
        if (!strcmp(cmd, "PEND")) {
            if (!_staging) { err("no PBEGIN"); return; }
            _staging = false;
            if (!_prof->save(_pvid, _ppid, _pname, _pch, _pcal, _pmid, _psf, _ptm, _ptmc, _ptso, _ppio, _pout, _pr2, _pco, _pta, _pls, _pmx)) { err("storage write failed (SD card / flash)"); return; }
            uint16_t av, ap;
            bool is_active = _ui->activeProfile(av, ap) && av == _pvid && ap == _ppid;
            _ui->companionProfilesChanged();
            if (is_active) _ui->companionLoadProfile(_pvid, _ppid);   // live copy follows the stored one
            ok(); changed(); return;
        }
        if (!strcmp(cmd, "PLOAD")) {
            if (!parseId(arg, vid, pid, nullptr)) { err("format"); return; }
            if (_ui->companionLoadProfile(vid, pid)) { ok(); changed(); } else err("not found");
            return;
        }
        // ── kezdőképernyő-elrendezés ────────────────────────────────────────
        if (!strcmp(cmd, "HGET") || !strcmp(cmd, "HBEGIN") || !strcmp(cmd, "HDEL")) {
            bool def = !strncmp(arg, "DEF", 3);
            if (!def && !parseId(arg, vid, pid, nullptr)) { err("format"); return; }
            if (def) vid = pid = 0;
            if (!strcmp(cmd, "HGET")) {
                long n = HomeFiles::read(def, vid, pid, _hbuf, sizeof _hbuf);
                if (n <= 0) { line("none"); ok(); return; }
                static const char* const X = "0123456789ABCDEF";
                for (long o = 0; o < n; o += 48) {
                    char hx[2 * 48 + 1]; int k = 0;
                    for (long i = o; i < n && i < o + 48; i++) { hx[k++] = X[_hbuf[i] >> 4]; hx[k++] = X[_hbuf[i] & 15]; }
                    hx[k] = 0; line("h=%s", hx);
                }
                ok(); return;
            }
            if (!strcmp(cmd, "HDEL")) { if (def) { err("format"); return; } HomeFiles::remove(vid, pid); ok(); changed(); return; }
            _hdef = def; _hvid = vid; _hpid = pid; _hn = 0; _hstage = true; ok(); return;
        }
        if (!strcmp(cmd, "HDATA")) {
            if (!_hstage) { err("no HBEGIN"); return; }
            for (const char* p = arg; p[0] && p[1]; p += 2) {
                auto nib = [](char c) -> int { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
                int a = nib(p[0]), b = nib(p[1]);
                if (a < 0 || b < 0) { _hstage = false; err("bad hex"); return; }
                if (_hn >= sizeof _hbuf) { _hstage = false; err("too long"); return; }
                _hbuf[_hn++] = (uint8_t)(a << 4 | b);
            }
            ok(); return;
        }
        if (!strcmp(cmd, "HEND")) {
            if (!_hstage) { err("no HBEGIN"); return; }
            _hstage = false;
            if (!HomeFiles::write(_hdef, _hvid, _hpid, _hbuf, _hn)) { err("bad layout or storage write failed"); return; }
            ok(); changed(); return;
        }
        if (!strcmp(cmd, "PDEL")) {
            if (!parseId(arg, vid, pid, nullptr)) { err("format"); return; }
            if (_prof->remove(vid, pid)) { HomeFiles::remove(vid, pid); _ui->companionProfilesChanged(); ok(); changed(); } else err("not found");
            return;
        }
        if (!strcmp(cmd, "PREN")) {
            if (!parseId(arg, vid, pid, &rest)) { err("format"); return; }
            char nm[PROFILE_NAME_LEN]; cleanName(nm, rest);
            if (!nm[0]) { err("empty name"); return; }
            if (_prof->rename(vid, pid, nm)) { _ui->companionProfilesChanged(); ok(); changed(); } else err("not found");
            return;
        }
        err("unknown command");
    }
};

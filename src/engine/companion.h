#pragma once
#include <Arduino.h>
#include <stdarg.h>
#include "hal.h"
#include "config.h"
#include "config_manager.h"
#include "library.h"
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
//      adapter RX  <-  PIN_CRSF_TX (P4 IO32, S3 IO17)        adapter TX  ->  PIN_CRSF_RX (P4 IO33, S3 IO18)
//      adapter GND  -  GND                    3.3 V logic ONLY, 420000 baud
//
//  Disconnect the ELRS module first. Nothing changes while the page is not
//  connected: the CRSF engine just passes every received byte through the
//  tap below and the handshake is "HELLO\n". Once seen, the CRSF engine
//  steps aside (no RC frames, plain polarity, TX driven) until the page says
//  BYE, goes quiet for IDLE_MS, or the board is restarted.
//
//  WI-FI (second transport): the same text protocol also runs over the panel's Wi-Fi. The panel connects a WebSocket
//  to the link's MSG_TUNNEL message, and on the RP a SECOND (non-exclusive) Companion instance reads it. This does not get in
//  the way of the CRSF engine: the RC output keeps going, the session blocks nothing. It starts with the first incoming byte and
//  lets itself go after 12 s of silence. HELLO needs neither a tap nor an adapter.
//
//  PROTOCOL  (text, one command per line, replies end with OK or ERR <why>)
//      HELLO                      OK AnyTxCompanion 1
//      PING | BYE | REBOOT
//      GET                        k=v lines: every global + live profile value
//      SET k=v                    change one live value (RAM only)
//      APPLY                      apply side effects + write settings to flash
//      PSAVE                      live values -> the active radio + model (creates a new one if there is none)
//      RLIST                      "R rrrr vvvv pppp name" per radio, then "A rrrr mmmm" (the active one)
//      MLIST rrrr                 "M mmmm out name" per model of the radio
//      RGET rrrr                  name=, dev=vvvv,pppp, then the radio's k=v lines (ctl., cal., pio)
//      MGET rrrr mmmm             name=, then the model's k=v lines (in., mx., out., sf., ...)
//      RBEGIN rrrr vvvv pppp name uploading a radio (rrrr = 0: new); RSET k=v; REND -> "id=rrrr"
//      MBEGIN rrrr mmmm name      uploading a model under the radio (mmmm = 0: new); MSET k=v; MEND -> "id=mmmm"
//      RLOAD rrrr | MLOAD rrrr mmmm | RDEL rrrr | MDEL rrrr mmmm | RREN rrrr name | MREN rrrr mmmm name
//      HGET DEF|rrrr mmmm         the home screen layout ("h=<hex>" lines) or "none" (the model has none of its own)
//      HBEGIN DEF|rrrr mmmm       uploading a layout: HDATA <hex> (in pieces), then HEND (checks, writes)
//      HDEL rrrr mmmm             deleting the model's own layout (it uses the default)
//      LIVE 0|1                   stream "L ch0,..ch15" (CRSF units) at 10 Hz, plus
//                                 "LP raw0,..raw10,btnmask,ads" (panel I/O: ADC / pin level, pressed buttons, ADS1115 address or 0/1)
//  rrrr / mmmm / vvvv / pppp are hex. Key/value schema: see dumpGlobal() / dumpRadio() / dumpModel() below.
// ═══════════════════════════════════════════════════════════════════════════════

#define COMPANION_PROTO   2
#define COMPANION_IDLE_MS 12000

// Abstract interface of the text channel: the CRSF UART (USB serial adapter) or the panel's tunnel.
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
    // exclusive = a session running on the CRSF UART (takes over the line, stops RC); the tunnel instance is not exclusive.
    // changed: called after a saving/profile command (this makes the panel read everything again).
    void begin(CompIO* io, ConfigManager* cfg, Library* lib, CRSFEngine* crsf,
               Engine* ui, VoiceSink* voice, const uint16_t* live_ch, bool exclusive, void (*changed)() = nullptr) {
        _s = io; _cfg = cfg; _lib = lib; _crsf = crsf; _ui = ui; _voice = voice; _ch = live_ch;
        _excl = exclusive; _changed = changed;
        if (_excl) _crsf->setRxTap(companionTap);
    }

    bool active() const { return _active; }
    uint8_t dumpLines() const { return _dlines; }      // lines written in the last round (test)
    // Live values of the panel I/O for the LIVE stream (the engine fills them in every cycle)
    void setPanelLive(const int16_t* raw, const uint32_t* btn, const uint8_t* ads, const uint8_t* iox) { _praw = raw; _pbtn = btn; _pads = ads; _piox = iox; }

    // Call every loop() while the output mode is CRSF.
    void service() {
        _dlines = 0;
        if (!_active) {
            if (_excl) { if (g_comp_hello) { g_comp_hello = false; start(); } return; }
            if (!_s->available()) return;                       // tunnel: the first byte opens the session
            _active = true; _live = false; _n = 0; _overflow = false; _staging = 0; _dump = D_NONE; _last_rx = millis();
        }
        if (_dump != D_NONE) { _last_rx = millis(); dumpService(); return; }
        while (_dump == D_NONE && _s->available()) {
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
                snprintf(b + k, sizeof(b) - k, "%lu,%u,%u", (unsigned long)*_pbtn, (unsigned)(_pads ? *_pads : 0), (unsigned)(_piox ? *_piox : 0));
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
    Library*        _lib = nullptr;
    CRSFEngine*     _crsf = nullptr;
    Engine*         _ui = nullptr;
    VoiceSink*      _voice = nullptr;
    const uint16_t* _ch = nullptr;
    const int16_t*  _praw = nullptr;
    const uint32_t* _pbtn = nullptr;
    const uint8_t*  _piox = nullptr;
    const uint8_t*  _pads = nullptr;

    bool     _active = false, _live = false, _overflow = false;
    uint32_t _last_rx = 0, _last_live = 0;
    char     _line[160];
    uint8_t  _hbuf[sizeof(HomeLayout) + 64];      // working buffer of HGET / HBEGIN..HEND
    size_t   _hn = 0; uint16_t _hvid = 0, _hpid = 0; bool _hdef = false, _hstage = false;
    uint8_t  _n = 0;

    // Working copy for upload / download (one radio or one model at a time)
    RadioData       _prd;
    ModelData       _pmd;
    char            _pname[LIB_NAME] = {};
    uint16_t        _pr = 0, _pm = 0, _pvid = 0, _ppid = 0;
    uint8_t         _staging = 0;              // 0 none, 1 radio, 2 model

    // ── session ─────────────────────────────────────────────────────────────
    void start() {
        if (_excl) _crsf->beginSession();
        _active = true; _live = false; _n = 0; _overflow = false; _staging = 0; _dump = D_NONE;
        _last_rx = millis();
        line("OK AnyTxCompanion %d", COMPANION_PROTO);
    }
    void stop() {
        _live = false; _staging = 0; _dump = D_NONE;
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
        b[k++] = '\n'; _dlines++;
        _s->write((const uint8_t*)b, k);
        hal_wdt_feed();        // a long dump must not trip the 5 s watchdog
    }
    void changed()               { if (_changed) _changed(); }          // the panel reads everything again
    bool ok()                    { line("OK");        return true; }
    bool err(const char* why)    { line("ERR %s", why); return false; }

    // ── answer sent in parts (GET, RGET, MGET) ───────────────────────
    // Writing the whole list would stop the engine loop on the S3 for 14 ms, and the RC frames with it. So dump*() writes one item
    // (the k-th; false: no more), and service() sends only a few lines per loop. The next command is not read until then.
    enum Dump : uint8_t { D_NONE, D_GLOBAL, D_RADIO, D_MODEL, D_LIB_RADIO, D_LIB_MODEL };
    static const uint8_t DUMP_LINES = 3, DUMP_ITEMS = 24;    // the loop stops after this many lines (an item is 1-6 short lines), or looks at no more than this many items
    Dump     _dump = D_NONE;
    uint16_t _dpos = 0;
    uint8_t  _dlines = 0;
    void dumpStart(Dump d) { _dump = d; _dpos = 0; }
    // Is the k-th item in the section of n items? If so, i is its number within the section; if not, k moves past the section.
    static bool at(uint16_t n, uint16_t& k, uint8_t& i) { if (k < n) { i = (uint8_t)k; return true; } k = (uint16_t)(k - n); return false; }
    void dumpService() {
        for (uint8_t n = 0; n < DUMP_ITEMS && _dlines < DUMP_LINES; n++) {
            bool more = false;
            switch (_dump) {
                case D_GLOBAL:    more = dumpGlobal(_dpos); break;
                case D_RADIO:     more = dumpRadio(_cfg->cfg.rd, _dpos); break;
                case D_MODEL:     more = dumpModel(_cfg->cfg.md, _dpos); break;
                case D_LIB_RADIO: more = dumpRadio(_prd, _dpos); break;
                case D_LIB_MODEL: more = dumpModel(_pmd, _dpos); break;
                case D_NONE:      return;
            }
            if (more) { _dpos++; continue; }
            if (_dump == D_GLOBAL) dumpStart(D_RADIO);
            else if (_dump == D_RADIO) dumpStart(D_MODEL);
            else { _dump = D_NONE; ok(); return; }
        }
    }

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
        for (; *src && k < LIB_NAME - 1; src++)
            if (*src >= 32 && *src < 127 && *src != '=') dst[k++] = *src;
        while (k && dst[k - 1] == ' ') k--;
        dst[k] = 0;
    }
    // Name in the k=v line: the part after the comma (may contain spaces)
    static void setIoName(char* n, int len, const char* v) {
        char b[24]; size_t k = 0;
        for (; *v && k < sizeof b - 1 && (int)k < len; v++) if (*v >= 32 && *v < 127 && *v != '=' && *v != ',') b[k++] = *v;
        b[k] = 0; io_set_name(n, len, b);
    }

    // ── key/value schema: the radio (input profile) ────────────────────────────
    bool dumpRadio(const RadioData& r, uint16_t k) {
        uint8_t i = 0;
        if (at(1, k, i)) {
            line("pio=%d", r.panel_io_on ? 1 : 0);
            return true;
        }
        if (at(1, k, i)) {
            { char b[100]; int k = snprintf(b, sizeof b, "tbtn=");          // trim buttons: T1..T8 up, then T1..T8 down (255 = none)
              for (int i = 0; i < TRIM_MAX; i++) k += snprintf(b + k, sizeof b - k, i ? ",%u" : "%u", r.tbtn.up[i]);
              for (int i = 0; i < TRIM_MAX; i++) k += snprintf(b + k, sizeof b - k, ",%u", r.tbtn.dn[i]);
              line("%s", b); }
            return true;
        }
        if (at(CTL_MAX, k, i)) {               // ctl.N=type,index,trim,name (type 0 = empty; trim 0 = none, 1..8 = T1..T8)
            const WireControl& c = r.ctl[i]; char nm[CTL_NAME + 1];
            if (c.type == LSO_NONE) return true;
            line("ctl.%u=%u,%u,%u,%s", i, c.type, c.idx, c.trim, io_name(c.name, CTL_NAME, nm, sizeof nm));
            return true;
        }
        if (at(MAX_INPUT_AXES, k, i)) {
            const AxisCal& a = r.cal[i];
            line("cal.%u=%d,%d,%d,%u", i, a.min, a.center, a.max, a.deadband);
            return true;
        }
        return false;
    }
    bool setRadio(RadioData& r, const char* key, const char* val) {
        long a[8];
        if (!strcmp(key, "pio")) { if (parseList(val, a, 1) != 1) return false; r.panel_io_on = a[0] == 1; return true; }
        if (!strcmp(key, "tbtn")) {
            long b[2 * TRIM_MAX]; if (parseList(val, b, 2 * TRIM_MAX) != 2 * TRIM_MAX) return false;
            WireTrimBtns t; for (int i = 0; i < TRIM_MAX; i++) { t.up[i] = (uint8_t)cl(b[i], 0, 255); t.dn[i] = (uint8_t)cl(b[TRIM_MAX + i], 0, 255); }
            if (!trimbtns_valid(t)) return false;
            r.tbtn = t; return true;
        }
        if (!strncmp(key, "ctl.", 4)) {
            long i = atol(key + 4); if (i < 0 || i >= CTL_MAX) return false;
            char* e; long t = strtol(val, &e, 10); if (e == val || *e != ',') return false;
            const char* q = e + 1; long x = strtol(q, &e, 10); if (e == q || *e != ',') return false;
            q = e + 1; long tr = strtol(q, &e, 10); if (e == q) return false;
            WireControl c{}; c.type = (uint8_t)cl(t, 0, 255); c.idx = (uint8_t)cl(x, 0, 255); c.trim = (uint8_t)cl(tr, 0, 255);
            if (*e == ',') setIoName(c.name, CTL_NAME, e + 1); else if (*e) return false;
            if (!control_valid(c)) return false;
            r.ctl[i] = c.type == LSO_NONE ? WireControl{} : c; return true;
        }
        if (!strncmp(key, "cal.", 4)) {
            long i = atol(key + 4);
            if (i < 0 || i >= MAX_INPUT_AXES || parseList(val, a, 4) != 4) return false;
            r.cal[i].min = cl(a[0], -32768, 32767);  r.cal[i].center = cl(a[1], -32768, 32767);
            r.cal[i].max = cl(a[2], -32768, 32767);  r.cal[i].deadband = cl(a[3], 0, 25);
            return true;
        }
        return false;
    }

    // ── key/value schema: the model ─────────────────────────────────────────
    bool dumpModel(const ModelData& m, uint16_t k) {
        uint8_t i = 0;
        if (at(1, k, i)) {
            line("mid=%u", m.model_id);
            line("tso=%u", m.trim_sound_off);
            line("pout=%u", m.profile_out);
            line("img=%s", m.image);                               // the model's picture (in the SD images folder)
            return true;
        }
        char nm[IO_NAME + 1];
        if (at(NUM_INPUTS, k, i)) {
            line("in.%u.name=%s", i, io_name(m.in_name[i].name, IO_NAME, nm, sizeof nm));
            return true;
        }
        if (at(EXPO_MAX, k, i)) {             // input line: input, source, weight, offset, curve (kind, value), switch, flags, trim
            const WireExpo& e = m.expo[i];
            if (e.src_type == LSO_NONE) return true;
            line("ex.%u=%u,%u,%u,%d,%d,%u,%d,%u,%u,%u,%u", i, e.chn, e.src_type, e.src_idx, e.weight, e.offset, e.curve.type, e.curve.value, e.sw_type, e.sw_idx, e.flags, e.trim);
            return true;
        }
        if (at(MIXL_MAX, k, i)) {             // mix line: destination, source, weight, offset, curve, switch, flags, mode, delay up / down, slow up / down
            const WireMixLine& x = m.mixl[i];
            if (x.src_type == LSO_NONE) return true;
            line("mx.%u=%u,%u,%u,%d,%d,%u,%d,%u,%u,%u,%u,%u,%u,%u,%u", i, x.dest, x.src_type, x.src_idx, x.weight, x.offset, x.curve.type, x.curve.value,
                 x.sw_type, x.sw_idx, x.flags, x.mltpx, x.delay_up, x.delay_dn, x.slow_up, x.slow_dn);
            return true;
        }
        if (at(NUM_OUTPUTS, k, i)) {          // output: flags, min, max, subtrim (tenths of a %), curve, failsafe mode, value
            const WireOutput& o = m.out[i];
            line("out.%u=%u,%d,%d,%d,%d,%u,%d", i, o.flags, o.min, o.max, o.subtrim, o.curve, o.fs_mode, o.fs_value);
            line("out.%u.name=%s", i, io_name(o.name, IO_NAME, nm, sizeof nm));
            return true;
        }
        if (at(CURVE_MAX, k, i)) {            // curve: kind, smooth, number of points, the y values, (custom) the inner x values
            const WireCurve& c = m.curve[i];
            char b[160]; int k = snprintf(b, sizeof b, "cv.%u=%u,%u,%u", i, c.type, c.smooth, c.points);
            for (int p = 0; p < c.points; p++) k += snprintf(b + k, sizeof b - k, ",%d", c.y[p]);
            if (c.type == 1) for (int p = 0; p < c.points - 2; p++) k += snprintf(b + k, sizeof b - k, ",%d", c.x[p]);
            line("%s", b);
            char cn[CURVE_NAME + 1]; line("cv.%u.name=%s", i, io_name(c.name, CURVE_NAME, cn, sizeof cn));
            return true;
        }
        if (at(1, k, i)) {
            { const WireTrims& t = m.trims;
              line("trim=%d,%d,%d,%d,%d,%d,%d,%d,%u", t.v[0], t.v[1], t.v[2], t.v[3], t.v[4], t.v[5], t.v[6], t.v[7], t.step); }
            return true;
        }
        if (at(GVAR_MAX, k, i)) {             // global variable: value, min, max, decimals, popup
            const WireGVar& g = m.gv[i]; char gn[CURVE_NAME + 1];
            line("gv.%u=%d,%d,%d,%u,%u", i, g.value, g.min, g.max, g.prec, g.popup);
            line("gv.%u.name=%s", i, io_name(g.name, CURVE_NAME, gn, sizeof gn));
            return true;
        }
        if (at(MAX_SPECIAL_FUNCS, k, i)) {
            const SpecialFunction& f = m.sf[i];
            line("sf.%u=%d,%d,%u,%d,%d,%d,%u,%d,%d,%u,%u,%u,%u", i, (int)f.type, (int)f.trig_type,
                 f.trig_index, f.trig_threshold, f.trig_rising, f.fire_active, f.override_ch,
                 f.override_pct, f.type == SFType::ADJUST_GV ? (int)(int16_t)f.sound_track : (int)f.sound_track, f.timer_idx, f.timer_set_s, f.vol_min, f.vol_max);
            return true;
        }
        if (at(TELEM_MAX_ALARMS, k, i)) {     // telemetry alarm: sensor, above (1) / below (0), threshold (fixed decimals), sound (0 = beep)
            const WireTAlarm& t = m.talarm[i];
            line("ta.%u=%u,%u,%ld,%u", i, t.sensor, t.above, (long)t.value, t.track);
            return true;
        }
        if (at(LS_MAX, k, i)) {               // logic switch: function, a, b, negation, AND, x, x2, delay, duration
            const WireLogic& l = m.ls[i];
            line("ls.%u=%u,%u,%u,%u,%u,%u,%u,%u,%ld,%d,%u,%u", i, l.func, l.a_type, l.a_idx, l.b_type, l.b_idx, l.neg,
                 l.and_type, l.and_idx, (long)l.x, (int)l.x2, l.delay, l.duration);
            return true;
        }
        if (at(MAX_TIMERS, k, i)) {
            line("tm.%u=%d,%d,%u,%d", i, m.timers[i].enabled, (int)m.timers[i].kind, m.timers[i].start_s, m.timer_minute_call[i]);
            return true;
        }
        return false;
    }

    static bool idxKey(const char* key, const char* pre, long max, long& i, const char*& rest) {
        size_t n = strlen(pre); if (strncmp(key, pre, n)) return false;
        char* e; i = strtol(key + n, &e, 10);
        if (e == key + n || i < 0 || i >= max) return false;
        rest = e; return true;
    }

    bool setModel(ModelData& m, const char* key, const char* val) {
        long a[16]; long i; const char* r;
        if (!strcmp(key, "mid")) { if (parseList(val, a, 1) != 1) return false; m.model_id = cl(a[0], 0, 255); return true; }
        if (!strcmp(key, "pout")) { if (parseList(val, a, 1) != 1 || a[0] < 0 || a[0] > 3) return false; m.profile_out = (uint8_t)a[0]; return true; }
        if (!strcmp(key, "img")) {
            char b[MODEL_IMG_NAME] = {}; size_t n = strlen(val); if (n >= sizeof b) return false;
            memcpy(b, val, n); if (!img_name_ok(b, sizeof b)) return false;
            memcpy(m.image, b, sizeof b); return true;
        }
        if (!strcmp(key, "tso")) { if (parseList(val, a, 1) != 1) return false; m.trim_sound_off = (uint16_t)(a[0] & 0xFFFF); return true; }
        if (idxKey(key, "in.", NUM_INPUTS, i, r)) {
            if (strcmp(r, ".name")) return false;
            setIoName(m.in_name[i].name, IO_NAME, val); return true;
        }
        if (idxKey(key, "ex.", EXPO_MAX, i, r)) {
            if (*r || parseList(val, a, 11) != 11) return false;
            WireExpo e{};
            e.chn = (uint8_t)cl(a[0], 0, 255); e.src_type = (uint8_t)cl(a[1], 0, 255); e.src_idx = (uint8_t)cl(a[2], 0, 255);
            e.weight = (int16_t)cl(a[3], -2000, 2000); e.offset = (int16_t)cl(a[4], -2000, 2000);
            e.curve.type = (uint8_t)cl(a[5], 0, 255); e.curve.value = (int8_t)cl(a[6], -128, 127);
            e.sw_type = (uint8_t)cl(a[7], 0, 255); e.sw_idx = (uint8_t)cl(a[8], 0, 255); e.flags = (uint8_t)cl(a[9], 0, 255); e.trim = (uint8_t)cl(a[10], 0, 255);
            if (!expo_valid(e)) return false;
            m.expo[i] = e.src_type == LSO_NONE ? WireExpo{} : e; return true;
        }
        if (idxKey(key, "out.", NUM_OUTPUTS, i, r)) {
            WireOutput o = m.out[i];
            if (!strcmp(r, ".name")) { setIoName(o.name, IO_NAME, val); m.out[i] = o; return true; }
            if (*r || parseList(val, a, 7) != 7) return false;
            o.flags = (uint8_t)(a[0] & OUT_REVERSE); o.min = (int8_t)cl(a[1], -100, 0); o.max = (int8_t)cl(a[2], 0, 100);
            o.subtrim = (int16_t)cl(a[3], -1000, 1000); o.curve = (int8_t)cl(a[4], -CURVE_MAX, CURVE_MAX);
            o.fs_mode = (uint8_t)cl(a[5], 0, 1); o.fs_value = (int8_t)cl(a[6], -100, 100);
            m.out[i] = o; return true;
        }
        if (idxKey(key, "cv.", CURVE_MAX, i, r)) {
            WireCurve c = m.curve[i];
            if (!strcmp(r, ".name")) { char b[16]; size_t k = 0; for (const char* p = val; *p && k < CURVE_NAME; p++) if (*p >= 32 && *p < 127 && *p != ',') b[k++] = *p; b[k] = 0;
                                       io_set_name(c.name, CURVE_NAME, b); m.curve[i] = c; return true; }
            long b[3 + CURVE_PTS + CURVE_PTS - 2]; int n = parseList(val, b, (int)(sizeof b / sizeof b[0]));
            if (*r || n < 5) return false;
            c.type = (uint8_t)cl(b[0], 0, 1); c.smooth = (uint8_t)cl(b[1], 0, 1); c.points = (uint8_t)cl(b[2], 2, CURVE_PTS);
            if (n != 3 + c.points + (c.type == 1 ? c.points - 2 : 0)) return false;
            memset(c.y, 0, sizeof c.y); memset(c.x, 0, sizeof c.x);
            for (int p = 0; p < c.points; p++) c.y[p] = (int8_t)cl(b[3 + p], -100, 100);
            if (c.type == 1) for (int p = 0; p < c.points - 2; p++) c.x[p] = (int8_t)cl(b[3 + c.points + p], -99, 99);
            if (!curve_valid(c)) return false;
            m.curve[i] = c; return true;
        }
        if (!strcmp(key, "trim")) {
            if (parseList(val, a, 9) != 9) return false;
            for (int k = 0; k < TRIM_MAX; k++) m.trims.v[k] = (int8_t)cl(a[k], -100, 100);
            m.trims.step = (uint8_t)cl(a[8], 1, 25); return true;
        }
        if (idxKey(key, "gv.", GVAR_MAX, i, r)) {
            WireGVar g = m.gv[i];
            if (!strcmp(r, ".name")) { char b[16]; size_t k = 0; for (const char* p = val; *p && k < CURVE_NAME; p++) if (*p >= 32 && *p < 127 && *p != ',') b[k++] = *p; b[k] = 0;
                                       io_set_name(g.name, CURVE_NAME, b); m.gv[i] = g; return true; }
            if (*r || parseList(val, a, 5) != 5) return false;
            g.min = (int16_t)cl(a[1], -1024, 1024); g.max = (int16_t)cl(a[2], -1024, 1024); g.value = (int16_t)cl(a[0], g.min, g.max);
            g.prec = a[3] == 1; g.popup = a[4] == 1;
            if (!gvar_valid(g)) return false;
            m.gv[i] = g; return true;
        }
        if (!strncmp(key, "sf.", 3)) {
            i = atol(key + 3);
            if (i < 0 || i >= MAX_SPECIAL_FUNCS || parseList(val, a, 13) != 13) return false;
            SpecialFunction& f = m.sf[i];
            f.type = (SFType)cl(a[0], 0, (long)SFType::_COUNT - 1);
            f.trig_type = (SourceType)cl(a[1], 0, 8);   f.trig_index = cl(a[2], 0, 31);
            if (f.trig_type == SourceType::VAXIS || !panelSrcIndexOk(f.trig_type, f.trig_index) || (f.trig_type == SourceType::LOGIC && f.trig_index >= LS_MAX))
                { f.trig_type = SourceType::NONE; f.trig_index = 0; }
            // a channel is compared in %; the web page used to write raw units here, those are converted (old backups too)
            if (f.trig_type == SourceType::CHANNEL) f.trig_threshold = (int16_t)cl(a[3] < -100 || a[3] > 100 ? a[3] * 100 / 32767 : a[3], -100, 100);
            else f.trig_threshold = cl(a[3], -32768, 32767);
            f.trig_rising = a[4] != 0;
            f.fire_active = a[5] != 0;                  f.override_ch = cl(a[6], 0, f.type == SFType::SAY_VALUE ? TS_COUNT - 1 : f.type == SFType::ADJUST_GV ? GVAR_MAX - 1 : CRSF_NUM_CHANNELS - 1);
            f.override_pct = cl(a[7], -100, 100);       f.sound_track = f.type == SFType::ADJUST_GV ? (uint16_t)(int16_t)cl(a[8], -1024, 1024) : (uint16_t)cl(a[8], 0, 3000);
            f.timer_idx = cl(a[9], 0, MAX_TIMERS - 1);  f.timer_set_s = cl(a[10], 0, 5999);
            f.vol_min = cl(a[11], 0, 30);               f.vol_max = cl(a[12], 0, 30);
            if (f.type == SFType::SAY_VALUE && (f.override_ch == TS_NONE || !TELEM_SENSORS[f.override_ch].numeric || f.timer_set_s > 600)) return false;
            return true;
        }
        if (!strncmp(key, "ta.", 3)) {
            i = atol(key + 3);
            if (i < 0 || i >= TELEM_MAX_ALARMS || parseList(val, a, 4) != 4) return false;
            WireTAlarm t; t.sensor = (uint8_t)cl(a[0], 0, TS_COUNT - 1); t.above = a[1] != 0; t.value = (int32_t)a[2]; t.track = (uint16_t)cl(a[3], 0, 3000);
            if (!talarm_valid(t)) return false;
            m.talarm[i] = t;
            return true;
        }
        if (idxKey(key, "mx.", MIXL_MAX, i, r)) {
            if (*r || parseList(val, a, 15) != 15) return false;
            WireMixLine x{};
            x.dest = (uint8_t)cl(a[0], 0, 255); x.src_type = (uint8_t)cl(a[1], 0, 255); x.src_idx = (uint8_t)cl(a[2], 0, 255);
            x.weight = (int16_t)cl(a[3], -2000, 2000); x.offset = (int16_t)cl(a[4], -2000, 2000);
            x.curve.type = (uint8_t)cl(a[5], 0, 255); x.curve.value = (int8_t)cl(a[6], -128, 127);
            x.sw_type = (uint8_t)cl(a[7], 0, 255); x.sw_idx = (uint8_t)cl(a[8], 0, 255); x.flags = (uint8_t)cl(a[9], 0, 255); x.mltpx = (uint8_t)cl(a[10], 0, 255);
            x.delay_up = (uint8_t)cl(a[11], 0, 250); x.delay_dn = (uint8_t)cl(a[12], 0, 250); x.slow_up = (uint8_t)cl(a[13], 0, 250); x.slow_dn = (uint8_t)cl(a[14], 0, 250);
            if (!mixl_valid(x)) return false;
            m.mixl[i] = x.src_type == LSO_NONE ? WireMixLine{} : x;
            return true;
        }
        if (!strncmp(key, "ls.", 3)) {
            i = atol(key + 3);
            if (i < 0 || i >= LS_MAX || parseList(val, a, 12) != 12) return false;
            WireLogic l{};
            l.func = (uint8_t)cl(a[0], 0, 255); l.a_type = (uint8_t)cl(a[1], 0, 255); l.a_idx = (uint8_t)cl(a[2], 0, 255);
            l.b_type = (uint8_t)cl(a[3], 0, 255); l.b_idx = (uint8_t)cl(a[4], 0, 255); l.neg = (uint8_t)cl(a[5], 0, 255);
            l.and_type = (uint8_t)cl(a[6], 0, 255); l.and_idx = (uint8_t)cl(a[7], 0, 255);
            l.x = (int32_t)cl(a[8], -1000000, 1000000); l.x2 = (int16_t)cl(a[9], -32768, 32767);
            l.delay = (uint8_t)cl(a[10], 0, 250); l.duration = (uint8_t)cl(a[11], 0, 250);
            if (!ls_valid(l)) return false;
            m.ls[i] = l;
            return true;
        }
        if (!strncmp(key, "tm.", 3)) {
            i = atol(key + 3);
            if (i < 0 || i >= MAX_TIMERS || parseList(val, a, 4) != 4) return false;
            m.timers[i].enabled = a[0] != 0;  m.timers[i].kind = (TimerKind)cl(a[1], 0, 1);
            m.timers[i].start_s = cl(a[2], 0, 5999);  m.timer_minute_call[i] = a[3] != 0;
            return true;
        }
        return false;
    }

    // ── key/value schema: global part ───────────────────────────────────────
    bool dumpGlobal(uint16_t k) {
        uint8_t i = 0;
        const AppConfig& c = _cfg->cfg;
        if (at(1, k, i)) {
            line("mode=%d", (int)c.mode);
            line("out=%d", (int)c.out_mode);
            line("inv=%d", c.crsf_invert);
            line("hd=%d", c.crsf_half_duplex);
            return true;
        }
        if (at(1, k, i)) {
            line("single=%d", c.crsf_single_pin);
            line("autopol=%d", c.crsf_auto_pol);
            line("hidport=%u", c.hid_port);
            if (BOARD_USB_SHARED) line("usb=%u", c.usb_port);      // on a board with separate ports there is nothing to choose
            line("raw=%d", c.force_raw_hid);
            line("stall=%d", c.stall_recovery);
            return true;
        }
        if (at(1, k, i)) {
            line("ppm=%u,%u,%u,%d", c.ppm.channels, c.ppm.frame_us, c.ppm.pulse_us, c.ppm.invert);
            line("thr=%d,%u", c.thr_check, c.thr_ch);
            line("loss=%d,%u", (int)c.loss_action, c.loss_grace_ms);
            line("snd=%d,%u", c.sound.enabled, c.sound.volume);
            return true;
        }
        if (at(1, k, i)) {
            { char b[120]; int k = 0;
              for (uint8_t i = 0; i < SOUND_EVENT_COUNT; i++)
                  k += snprintf(b + k, sizeof(b) - k, i ? ",%u" : "%u", c.sound.event_track[i]);
              line("snd.ev=%s", b); }
            return true;
        }
        if (at(MAX_SOUND_TRIGGERS, k, i)) {
            const SoundTrigger& t = c.sound.triggers[i];
            line("snd.tg.%u=%d,%u,%d,%d,%u", i, (int)t.type, t.index, t.threshold, t.rising, t.track);
            return true;
        }
        if (at(1, k, i)) {
            line("inact=%d,%u", c.inactivity.enabled, c.inactivity.minutes);
            return true;
        }
        if (at(PANEL_SLOTS, k, i)) {            // pin.N=gpio|ADS channel,function,invert,min,centre,max,deadband,kind (0 digital, 1 analog too, 2 ADS1115, 3 RP2040 expander)
            const PanelPinCfg& p = panelSlotCfg(c, i);
            line("pin.%u=%d,%d,%d,%d,%d,%d,%u,%d", i, panelSlotIsIox(i) ? IOX_ADC_GPIO0 + i - PANEL_IOX0 : panelSlotIsAds(i) ? i - PANEL_IO_PINS : PANEL_IO_GPIO[i], (int)p.func, p.invert, p.min, p.center, p.max,
                 p.deadband, panelSlotIsIox(i) ? 3 : panelSlotIsAds(i) ? 2 : (panelPinAnalog(i) ? 1 : 0));
            return true;
        }
        return false;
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
        if (!strcmp(key, "usb"))     { if (!one(0, 1, x)) return false; c.usb_port = x; return true; }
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
        if (!strncmp(key, "pin.", 4)) {                         // pin.N=function,invert,min,centre,max,deadband  (or the 8-item form of GET)
            long i = atol(key + 4), b[8]; int n = parseList(val, b, 8);
            if (i < 0 || i >= PANEL_SLOTS || (n != 6 && n != 8)) return false;
            const long* q = n == 8 ? b + 1 : b;                  // 8 items: gpio, ..., kind (information only)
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
    static bool parseHex(const char*& s, uint16_t& v) {
        char* e; while (*s == ' ') s++;
        unsigned long a = strtoul(s, &e, 16); if (e == s || a > 0xFFFF) return false;
        v = (uint16_t)a; s = e; return true;
    }

    void handle(char* l) {
        char* arg = strchr(l, ' ');
        if (arg) { *arg++ = 0; while (*arg == ' ') arg++; } else arg = (char*)"";
        const char* cmd = l;
        const char* q = arg;
        uint16_t r = 0, m = 0, vid = 0, pid = 0;

        if (!strcmp(cmd, "HELLO"))  { line("OK AnyTxCompanion %d", COMPANION_PROTO); return; }
        if (!strcmp(cmd, "PING"))   { ok(); return; }
        if (!strcmp(cmd, "BYE"))    { ok(); stop(); return; }
        if (!strcmp(cmd, "LIVE"))   { _live = (*arg == '1'); ok(); return; }
        if (!strcmp(cmd, "REBOOT")) {
            ok(); _s->flush(); _cfg->save(); delay(100); anytxRebootDeliberate(); return;
        }

        if (!strcmp(cmd, "GET")) {
            dumpStart(D_GLOBAL); return;
        }
        if (!strcmp(cmd, "SET")) {
            char* eq = strchr(arg, '=');
            if (!eq) { err("format"); return; }
            *eq = 0;
            if (setGlobal(arg, eq + 1) || setRadio(_cfg->cfg.rd, arg, eq + 1) || setModel(_cfg->cfg.md, arg, eq + 1)) { _cfg->markDirty(); ok(); }
            else err("bad key or value");
            return;
        }
        if (!strcmp(cmd, "APPLY")) {
            if (_voice) { _voice->setEnabled(_cfg->cfg.sound.enabled); _voice->setVolume(_cfg->cfg.sound.volume); }
            _ui->resetTimers();
            if (_cfg->save()) { ok(); changed(); } else err("storage write failed (SD card / flash)");
            return;
        }

        // ── the library ──────────────────────────────────────────────────────
        if (!_lib || !_lib->available()) { err("no filesystem"); return; }

        if (!strcmp(cmd, "PSAVE")) {
            if (_ui->saveActive() == SaveResult::OK) { ok(); changed(); } else err("storage write failed (SD card / flash)");
            return;
        }
        if (!strcmp(cmd, "RLIST")) {
            LibItem it[16]; int tot = 0;
            for (int off = 0; ; off += 16) {
                int n = _lib->listRadios(it, 16, off, &tot);
                for (int k = 0; k < n; k++) line("R %04X %04X %04X %s", it[k].id, it[k].vid, it[k].pid, it[k].name);
                if (n < 16) break;
            }
            line("A %04X %04X", _ui->curRadio(), _ui->curModel());
            ok(); return;
        }
        if (!strcmp(cmd, "MLIST")) {
            if (!parseHex(q, r)) { err("format"); return; }
            if (!_lib->radioExists(r)) { err("not found"); return; }
            LibItem it[16]; int tot = 0;
            for (int off = 0; ; off += 16) {
                int n = _lib->listModels(r, it, 16, off, &tot);
                for (int k = 0; k < n; k++) line("M %04X %u %s", it[k].id, it[k].out_sel, it[k].name);
                if (n < 16) break;
            }
            ok(); return;
        }
        if (!strcmp(cmd, "RGET")) {
            if (!parseHex(q, r)) { err("format"); return; }
            if (!_lib->loadRadio(r, _prd, _pname, &vid, &pid)) { err("not found"); return; }
            line("name=%s", _pname); line("dev=%04X,%04X", vid, pid);
            dumpStart(D_LIB_RADIO); return;
        }
        if (!strcmp(cmd, "MGET")) {
            if (!parseHex(q, r) || !parseHex(q, m)) { err("format"); return; }
            if (!_lib->loadModel(r, m, _pmd, _pname)) { err("not found"); return; }
            line("name=%s", _pname);
            dumpStart(D_LIB_MODEL); return;
        }
        if (!strcmp(cmd, "RBEGIN")) {
            if (!parseHex(q, r) || !parseHex(q, vid) || !parseHex(q, pid)) { err("format"); return; }
            if (r && !_lib->radioExists(r)) { err("not found"); return; }
            _prd = RadioData(); cleanName(_pname, q);
            if (!_pname[0]) snprintf(_pname, sizeof _pname, "DEVICE");
            _pr = r; _pvid = vid; _ppid = pid; _staging = 1;
            ok(); return;
        }
        if (!strcmp(cmd, "MBEGIN")) {
            if (!parseHex(q, r) || !parseHex(q, m)) { err("format"); return; }
            if (!_lib->radioExists(r) || (m && !_lib->modelExists(r, m))) { err("not found"); return; }
            _pmd = ModelData(); cleanName(_pname, q);
            if (!_pname[0]) snprintf(_pname, sizeof _pname, "MODEL");
            _pr = r; _pm = m; _staging = 2;
            ok(); return;
        }
        if (!strcmp(cmd, "RSET") || !strcmp(cmd, "MSET")) {
            if (_staging != (cmd[0] == 'R' ? 1 : 2)) { err("no BEGIN"); return; }
            char* eq = strchr(arg, '=');
            if (!eq) { err("format"); return; }
            *eq = 0;
            bool okk = _staging == 1 ? setRadio(_prd, arg, eq + 1) : setModel(_pmd, arg, eq + 1);
            if (okk) ok(); else err("bad key or value");
            return;
        }
        if (!strcmp(cmd, "REND")) {
            if (_staging != 1) { err("no RBEGIN"); return; }
            _staging = 0; normRadioData(_prd);
            uint16_t id = _pr;
            if (id) { uint16_t lm = 0; RadioData* t = new RadioData(); _lib->loadRadio(id, *t, nullptr, nullptr, nullptr, &lm); delete t;
                      if (!_lib->saveRadio(id, _pvid, _ppid, _pname, lm, _prd)) id = 0; }
            else id = _lib->newRadio(_pvid, _ppid, _pname, _prd);
            if (!id) { err("storage write failed (SD card / flash)"); return; }
            if (id == _ui->curRadio()) { _cfg->cfg.rd = _prd; _cfg->markDirty(); }   // the live copy should follow the saved one
            _ui->companionLibraryChanged();
            line("id=%04X", id); ok(); changed(); return;
        }
        if (!strcmp(cmd, "MEND")) {
            if (_staging != 2) { err("no MBEGIN"); return; }
            _staging = 0; normModelData(_pmd);
            uint16_t id = _pm;
            if (id) { if (!_lib->saveModel(_pr, id, _pname, _pmd)) id = 0; }
            else id = _lib->newModel(_pr, _pname, _pmd);
            if (!id) { err("storage write failed (SD card / flash)"); return; }
            if (_pr == _ui->curRadio() && id == _ui->curModel()) { _cfg->cfg.md = _pmd; _cfg->markDirty(); }
            _ui->companionLibraryChanged();
            line("id=%04X", id); ok(); changed(); return;
        }
        if (!strcmp(cmd, "RLOAD")) {
            if (!parseHex(q, r)) { err("format"); return; }
            if (_ui->loadRadio(r, true)) { ok(); changed(); } else err("not found");
            return;
        }
        if (!strcmp(cmd, "MLOAD")) {
            if (!parseHex(q, r) || !parseHex(q, m)) { err("format"); return; }
            if ((r == _ui->curRadio() || _ui->loadRadio(r, false)) && _ui->loadModel(m, true)) { ok(); changed(); } else err("not found");
            return;
        }
        if (!strcmp(cmd, "RDEL")) {
            if (!parseHex(q, r)) { err("format"); return; }
            if (_ui->deleteRadio(r)) { ok(); changed(); } else err("not found");
            return;
        }
        if (!strcmp(cmd, "MDEL")) {
            if (!parseHex(q, r) || !parseHex(q, m)) { err("format"); return; }
            bool done = r == _ui->curRadio() ? _ui->deleteModel(m) : _lib->deleteModel(r, m);
            if (done) { HomeFiles::remove(r, m); ok(); changed(); } else err("not found");
            return;
        }
        if (!strcmp(cmd, "RREN") || !strcmp(cmd, "MREN")) {
            bool rad = cmd[0] == 'R';
            if (!parseHex(q, r) || (!rad && !parseHex(q, m))) { err("format"); return; }
            char nm[LIB_NAME]; cleanName(nm, q);
            if (!nm[0]) { err("empty name"); return; }
            bool done = rad ? _ui->renameRadio(r, nm)
                            : (r == _ui->curRadio() ? _ui->renameModel(m, nm) : (Engine::sanitizeName(nm, nm, sizeof nm) && _lib->renameModel(r, m, nm)));
            if (done) { ok(); changed(); } else err("not found");
            return;
        }
        // ── home screen layout ────────────────────────────────────────
        if (!strcmp(cmd, "HGET") || !strcmp(cmd, "HBEGIN") || !strcmp(cmd, "HDEL")) {
            bool def = !strncmp(arg, "DEF", 3);
            if (!def && !(parseHex(q, vid) && parseHex(q, pid))) { err("format"); return; }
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
        err("unknown command");
    }
};

#include "link_client.h"
#include <string.h>

#define REQ_TIMEOUT_MS   100
#define REQ_MAX_TRIES    4
#define LINK_DEAD_MS     2000
#define PING_MS          1000
#define HELLO_MS         500
#define FAST_HZ          30

void LinkClient::sendFrame(uint8_t type, uint8_t seq, const void* p, uint8_t len) {
    uint8_t b[ANYTX_LINK_MAX_FRAME];
    size_t n = linkEncode(b, type, seq, p, len);
    _t.write(b, n);
}

void LinkClient::sendHello() {
    WireHello h = {};
    h.proto = ANYTX_LINK_VERSION; h.role = 1; h.fw = 0x0100;
    sendFrame(MSG_HELLO, 0, &h, sizeof h);
}

// ── queue ─────────────────────────────────────────────────────────────────────
void LinkClient::enqueue(const Req& r, bool front) {
    if (_qn >= QMAX) { _m.err_count++; return; }      // full: dropped (the UI is faster than the line)
    if (front) { for (int i = _qn; i > 0; i--) _q[i] = _q[i - 1]; _q[0] = r; }
    else _q[_qn] = r;
    _qn++;
}

void LinkClient::put(uint8_t section, uint8_t index, const void* data, uint8_t len) {
    // Merging: if a SET (not sent yet) is already waiting for this key, it is overwritten.
    for (uint8_t i = 0; i < _qn; i++) {
        if (_q[i].isSet && _q[i].section == section && _q[i].index == index) {
            memcpy(_q[i].data + 2, data, len);
            return;
        }
    }
    Req r; r.type = MSG_CFG_SET; r.isSet = true; r.section = section; r.index = index;
    r.len = len + 2; r.data[0] = section; r.data[1] = index; memcpy(r.data + 2, data, len);
    enqueue(r);
}

void LinkClient::get(uint8_t section, uint8_t index) {
    Req r; r.type = MSG_CFG_GET; r.isGet = true; r.section = section; r.index = index;
    r.len = 2; r.data[0] = section; r.data[1] = index;
    enqueue(r);
}

void LinkClient::commit(bool toProfile) {
    Req r; r.type = MSG_CFG_COMMIT; r.len = 1; r.data[0] = toProfile ? 1 : 0; enqueue(r);
}
void LinkClient::command(uint8_t cmd, int32_t arg) {
    Req r; r.type = MSG_CMD; r.len = sizeof(WireCmd);
    WireCmd c; c.cmd = cmd; c.arg = arg; memcpy(r.data, &c, sizeof c); enqueue(r);
}
void LinkClient::profileCmd(const WireProfCmd& c) {
    Req r; r.type = MSG_PROF_CMD; r.len = sizeof c; memcpy(r.data, &c, sizeof c); enqueue(r);
}
bool LinkClient::tunnelSend(const uint8_t* d, size_t n) {
    size_t chunks = (n + LINK_TUNNEL_MAX - 1) / LINK_TUNNEL_MAX;
    if (!n) return true;
    if (!_m.hello_seen || (size_t)_qn + chunks + 8 > QMAX) return false;      // there is always room left for the UI's settings
    while (n) {
        size_t k = n < LINK_TUNNEL_MAX ? n : LINK_TUNNEL_MAX;
        Req r; r.type = MSG_TUNNEL; r.len = (uint8_t)k; memcpy(r.data, d, k); enqueue(r);
        d += k; n -= k;
    }
    return true;
}
void LinkClient::requestLib(uint8_t kind, uint16_t radio, uint16_t offset) {
    if (kind > LIB_MODELS) return;
    _m.lib_n[kind] = 0; _m.lib_off[kind] = offset; _m.lib_have[kind] = false; if (kind == LIB_MODELS) _m.lib_radio = radio; bump();
    WireLibReq q = { kind, radio, offset };
    Req r; r.type = MSG_PROF_LIST; r.len = sizeof q; memcpy(r.data, &q, sizeof q); enqueue(r);
}
void LinkClient::elrsRequest(uint8_t op) {
    if (op == 0) { for (auto& v : _m.elrs_valid) v = false; bump(); }          // searching again: the old tree is invalid
    Req r; r.type = MSG_ELRS_REQ; r.len = 1; r.data[0] = op; enqueue(r); }
void LinkClient::elrsWrite(const WireElrsWrite& w) {
    Req r; r.type = MSG_ELRS_WRITE; r.len = sizeof w; memcpy(r.data, &w, sizeof w); enqueue(r);
}

// ── synchronisation ──────────────────────────────────────────────────────────────────
// Number of sections and indices. The GETs are queued gradually (feedSync), so the ~300 requests do not fill the queue.
struct SyncSec { uint8_t sec; uint8_t n; };
static const SyncSec SYNC[] = {
    { CS_GLOBAL, 1 }, { CS_SOUND, 1 }, { CS_PROFILE, 1 }, { CS_TRIMS, 1 }, { CS_TRIMBTN, 1 },
    { CS_TIMER, LINK_MAX_TIMERS }, { CS_SF, LINK_MAX_SF }, { CS_TALARM, TELEM_MAX_ALARMS }, { CS_LOGIC, LS_MAX },
    { CS_INNAME, NUM_INPUTS }, { CS_EXPO, EXPO_MAX }, { CS_MIXL, MIXL_MAX }, { CS_OUTPUT, NUM_OUTPUTS }, { CS_CURVE, CURVE_MAX },
    { CS_GVAR, GVAR_MAX }, { CS_CONTROL, CTL_MAX }, { CS_CAL, LINK_MAX_AXES }, { CS_PANELIO, LINK_PANEL_SLOTS },
};
static const int SYNC_N = sizeof SYNC / sizeof SYNC[0];
static uint16_t syncTotal() { uint16_t t = 0; for (int k = 0; k < SYNC_N; k++) t += SYNC[k].n; return t; }

void LinkClient::startSync() {
    _qn = 0; _busy = false; _hold = false;            // the old requests belong to the previous session
    for (auto& o : _ok) o = 0;
    _m.synced = false; _m.sync_left = syncTotal();
    _sync_sec = 0; _sync_idx = 0; _syncing = true;
    command(CMD_STREAM_RATE, FAST_HZ);
    feedSync();
}

void LinkClient::feedSync() {
    while (_syncing && _qn < 24) {
        if (_sync_sec >= SYNC_N) { _syncing = false; break; }
        get(SYNC[_sync_sec].sec, (uint8_t)_sync_idx);
        if (++_sync_idx >= SYNC[_sync_sec].n) { _sync_idx = 0; _sync_sec++; }
    }
}

void LinkClient::checkSynced() {
    uint16_t left = 0;
    for (int k = 0; k < SYNC_N; k++) {
        uint8_t s = SYNC[k].sec; uint64_t want = SYNC[k].n >= 64 ? ~0ULL : ((1ULL << SYNC[k].n) - 1);
        uint64_t got = s < 20 ? _ok[s] & want : 0;
        left += (uint16_t)(SYNC[k].n - __builtin_popcountll(got));
    }
    _m.sync_left = left;
    _m.synced = left == 0;
}

const void* LinkClient::cacheFor(uint8_t s, uint8_t i, size_t& sz) {
    switch (s) {
        case CS_GLOBAL:  sz = sizeof _m.global; return &_m.global;
        case CS_SOUND:   sz = sizeof _m.sound;  return &_m.sound;
        case CS_PROFILE: sz = sizeof _m.prof;   return &_m.prof;
        case CS_TRIMS:   sz = sizeof _m.trims;  return &_m.trims;
        case CS_TRIMBTN: sz = sizeof _m.tbtn;   return &_m.tbtn;
        case CS_TIMER:   if (i < LINK_MAX_TIMERS)   { sz = sizeof _m.tm[0];  return &_m.tm[i]; }  break;
        case CS_SF:      if (i < LINK_MAX_SF)       { sz = sizeof _m.sf[0];  return &_m.sf[i]; }  break;
        case CS_TALARM:  if (i < TELEM_MAX_ALARMS)  { sz = sizeof _m.talarm[0]; return &_m.talarm[i]; } break;
        case CS_LOGIC:   if (i < LS_MAX)            { sz = sizeof _m.ls[0]; return &_m.ls[i]; } break;
        case CS_MIXL:    if (i < MIXL_MAX)          { sz = sizeof _m.mixl[0]; return &_m.mixl[i]; } break;
        case CS_EXPO:    if (i < EXPO_MAX)          { sz = sizeof _m.expo[0]; return &_m.expo[i]; } break;
        case CS_INNAME:  if (i < NUM_INPUTS)        { sz = sizeof _m.in_name[0]; return &_m.in_name[i]; } break;
        case CS_OUTPUT:  if (i < NUM_OUTPUTS)       { sz = sizeof _m.out[0]; return &_m.out[i]; } break;
        case CS_CURVE:   if (i < CURVE_MAX)         { sz = sizeof _m.curve[0]; return &_m.curve[i]; } break;
        case CS_GVAR:    if (i < GVAR_MAX)          { sz = sizeof _m.gv[0]; return &_m.gv[i]; } break;
        case CS_CONTROL: if (i < CTL_MAX)           { sz = sizeof _m.ctl[0]; return &_m.ctl[i]; } break;
        case CS_CAL:     if (i < LINK_MAX_AXES)     { sz = sizeof _m.cal[0]; return &_m.cal[i]; } break;
        case CS_PANELIO: if (i < LINK_PANEL_SLOTS)  { sz = sizeof _m.pio[0]; return &_m.pio[i]; } break;
    }
    return nullptr;
}

void LinkClient::applyCfg(uint8_t s, uint8_t i, const uint8_t* d, uint8_t n) {
    size_t sz = 0; void* dst = const_cast<void*>(cacheFor(s, i, sz));
    if (!dst || n != sz) return;
    memcpy(dst, d, sz);
    if (s < 20 && i < 64) _ok[s] |= 1ULL << i;
    bump();
    checkSynced();
}

// ── incoming frames ──────────────────────────────────────────────────────────
void LinkClient::complete() { _busy = false; }

void LinkClient::onFrame(const LinkFrame& f, uint32_t now) {
    _m.last_rx_ms = now;
    switch (f.type) {
    case MSG_HELLO: {
        if (f.len < sizeof(WireHello)) break;
        WireHello h; memcpy(&h, f.payload, sizeof h);
        _m.rp_fw = h.fw; _m.rp_cfg_version = h.cfg_version;
        _m.proto_mismatch = (h.proto != ANYTX_LINK_VERSION);
        // We synchronise again only on a new boot_id (RP restart); a repeated or
        // late HELLO answer is harmless. We never answer a HELLO.
        bool fresh = !_have_boot || h.boot_id != _boot_id;
        _boot_id = h.boot_id; _have_boot = true; _m.hello_seen = true;
        if (!_m.proto_mismatch && fresh) startSync();
        break; }
    case MSG_PONG: break;
    case MSG_FAST:
        if (f.len == sizeof(WireFast)) { memcpy(&_m.fast, f.payload, sizeof(WireFast)); _m.have_fast = true; }
        break;
    case MSG_SLOW:
        if (f.len == sizeof(WireSlow)) { memcpy(&_m.slow, f.payload, sizeof(WireSlow)); _m.have_slow = true; }
        break;
    case MSG_TELEM:
        if (f.len == sizeof(WireTelem)) { memcpy(&_m.telem, f.payload, sizeof(WireTelem)); _m.have_telem = true; }
        break;
    case MSG_EVENT:
        if (f.len == sizeof(WireEvent)) {
            WireEvent e; memcpy(&e, f.payload, sizeof e);
            if (e.ev == EV_PROFILE && e.arg == 0) startSync();   // radio / model change: reading every setting again (arg 1: only the library changed)
            if (_sink) _sink->onEvent(e.ev, e.arg);
        }
        break;
    case MSG_CFG_DATA:
        if (f.len >= 2) {
            applyCfg(f.payload[0], f.payload[1], f.payload + 2, f.len - 2);
            if (_busy && _cur.isGet && _cur.section == f.payload[0] && _cur.index == f.payload[1]) complete();
        }
        break;
    case MSG_ACK: case MSG_NAK:
        if (f.len == sizeof(WireAck)) {
            WireAck a; memcpy(&a, f.payload, sizeof a);
            if (_busy && a.of_type == _cur.type && a.of_seq == _cur_seq) {
                if (f.type == MSG_NAK && _cur.type == MSG_TUNNEL) {
                    if (a.code == ERR_BUSY) {                          // the RP's tunnel buffer is full: after a short wait the same again, with a new seq
                        Req r = _cur; complete(); enqueue(r, true); _hold_until = now + 15; _hold = true; break;
                    }
                    _tun_drop++;
                } else if (f.type == MSG_NAK) {
                    _m.err_count++;
                    // rejected SET: read back the real value so the cache does not lie
                    if (_cur.isSet) get(_cur.section, _cur.index);
                }
                complete();
            }
        }
        break;
    case MSG_TUNNEL:
        if (_tsink && f.len) _tsink->onTunnel(f.payload, f.len);
        break;
    case MSG_PROF_ITEM:
        if (f.len == sizeof(WireLibItem)) {
            WireLibItem p; memcpy(&p, f.payload, sizeof p);
            if (p.kind > LIB_MODELS) break;
            uint8_t k = p.kind;
            _m.lib_total[k] = p.total; _m.lib_have[k] = true;
            if (p.id && p.index >= _m.lib_off[k] && p.index < _m.lib_off[k] + LINK_LIB_PAGE) {
                uint8_t j = (uint8_t)(p.index - _m.lib_off[k]);
                _m.lib[k][j] = p; if (_m.lib_n[k] < j + 1) _m.lib_n[k] = j + 1;
            }
            bump();
        }
        break;
    case MSG_DIAG:
        if (f.len == sizeof(WireDiag)) { memcpy(&_m.diag, f.payload, sizeof(WireDiag)); _m.have_diag = true; bump(); }
        break;
    case MSG_ELRS_PARAM:
        if (f.len == sizeof(WireElrsParam)) {
            WireElrsParam p; memcpy(&p, f.payload, sizeof p);
            if (p.field_id < MODEL_MAX_ELRS) { _m.elrs[p.field_id] = p; _m.elrs_valid[p.field_id] = true; bump(); }
        }
        break;
    default: break;
    }
}

// ── sending / timing ─────────────────────────────────────────────────────────
void LinkClient::pump(uint32_t now) {
    if (_busy) {
        if (now - _sent_ms < REQ_TIMEOUT_MS) return;
        if (_cur.tries >= REQ_MAX_TRIES) {        // we give up
            _m.err_count++;
            Req r = _cur; _busy = false;
            // Dropped GET: back into the queue. Dropped SET: the cache already holds the NEW value, so
            // it is sent again with the current contents, and the RP always catches up sooner or later.
            if (r.isGet) { enqueue(r); }
            else if (r.isSet) {
                size_t sz = 0; const void* c = cacheFor(r.section, r.index, sz);
                if (c) put(r.section, r.index, c, (uint8_t)sz);
            }
            return;
        }
        _cur.tries++; _sent_ms = now;
        sendFrame(_cur.type, _cur_seq, _cur.data, _cur.len);   // the same seq: a SET is idempotent
        return;
    }
    if (_hold) { if ((int32_t)(now - _hold_until) < 0) return; _hold = false; }
    if (!_qn) return;
    _cur = _q[0];
    for (uint8_t i = 1; i < _qn; i++) _q[i - 1] = _q[i];
    _qn--;
    _cur_seq = ++_seq; _cur.tries = 1; _sent_ms = now; _busy = true;
    sendFrame(_cur.type, _cur_seq, _cur.data, _cur.len);
}

void LinkClient::poll() {
    uint32_t now = _t.ms();
    if (!_started) { _started = true; _last_ping = now; _last_hello = now - HELLO_MS; _m.last_rx_ms = now; }

    int c;
    while ((c = _t.read()) >= 0) {
        if (_parser.push((uint8_t)c)) onFrame(_parser.frame(), now);
    }

    bool alive = (now - _m.last_rx_ms) < LINK_DEAD_MS;
    if (!alive && _m.linked) {                    // we have lost the RP
        _m.hello_seen = false; _have_boot = false; _m.synced = false; _qn = 0; _busy = false;
    }
    _m.linked = alive && _m.hello_seen;

    if (!_m.hello_seen && now - _last_hello >= HELLO_MS) { _last_hello = now; sendHello(); }
    if (_m.hello_seen && now - _last_ping >= PING_MS)    { _last_ping = now; sendFrame(MSG_PING, 0, &now, sizeof now); }

    if (_m.hello_seen && !_m.proto_mismatch) { feedSync(); pump(now); }

    // Virtual buttons: immediately on a change, repeated every 250 ms while pressed (the engine treats them as released after 1 s).
    // The axes go on a change and always every 250 ms (so the position is restored after an engine restart too).
    bool vaxChanged = !_vax_once || memcmp(_vax, _vax_sent, sizeof _vax) != 0;
    if (_m.linked && !_m.proto_mismatch && (_virt != _virt_sent || vaxChanged || now - _virt_ms >= 250)) {
        uint8_t p[2 + LINK_MAX_VAXIS]; p[0] = (uint8_t)_virt; p[1] = (uint8_t)(_virt >> 8); memcpy(p + 2, _vax, sizeof _vax);
        _virt_sent = _virt; memcpy(_vax_sent, _vax, sizeof _vax); _vax_once = true; _virt_ms = now;
        sendFrame(MSG_VIRT, 0, p, sizeof p);
    }
    if (!_m.linked) _vax_once = false;
}

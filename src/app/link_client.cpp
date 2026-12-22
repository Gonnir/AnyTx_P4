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

// ── sor ───────────────────────────────────────────────────────────────────────
void LinkClient::enqueue(const Req& r, bool front) {
    if (_qn >= QMAX) { _m.err_count++; return; }      // tele: eldobjuk (a UI gyorsabb, mint a vonal)
    if (front) { for (int i = _qn; i > 0; i--) _q[i] = _q[i - 1]; _q[0] = r; }
    else _q[_qn] = r;
    _qn++;
}

void LinkClient::put(uint8_t section, uint8_t index, const void* data, uint8_t len) {
    // Összevonás: ha ugyanerre a kulcsra már vár (még el nem küldött) SET, felülírjuk.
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
    if (!_m.hello_seen || (size_t)_qn + chunks + 8 > QMAX) return false;      // a UI-beállításoknak mindig marad hely
    while (n) {
        size_t k = n < LINK_TUNNEL_MAX ? n : LINK_TUNNEL_MAX;
        Req r; r.type = MSG_TUNNEL; r.len = (uint8_t)k; memcpy(r.data, d, k); enqueue(r);
        d += k; n -= k;
    }
    return true;
}
void LinkClient::requestProfileList() { Req r; r.type = MSG_PROF_LIST; r.len = 0; enqueue(r); }
void LinkClient::elrsRequest(uint8_t op) {
    if (op == 0) { for (auto& v : _m.elrs_valid) v = false; bump(); }          // újrakeresés: a régi fa érvénytelen
    Req r; r.type = MSG_ELRS_REQ; r.len = 1; r.data[0] = op; enqueue(r); }
void LinkClient::elrsWrite(const WireElrsWrite& w) {
    Req r; r.type = MSG_ELRS_WRITE; r.len = sizeof w; memcpy(r.data, &w, sizeof w); enqueue(r);
}

// ── szinkron ──────────────────────────────────────────────────────────────────
void LinkClient::startSync() {
    _qn = 0; _busy = false; _hold = false;            // a régi kérések az előző munkamenetéi
    _m.ok_global = _m.ok_sound = _m.ok_prof = false;
    _m.ok_tm = 0; _m.ok_sf = _m.ok_cal = _m.ok_ch = 0; _m.ok_pio = 0; _m.ok_talarm = 0; _m.ok_ls = 0; _m.ok_mixl = 0;
    _m.synced = false;
    get(CS_GLOBAL, 0); get(CS_SOUND, 0); get(CS_PROFILE, 0);
    for (uint8_t i = 0; i < LINK_MAX_TIMERS; i++)   get(CS_TIMER,   i);
    for (uint8_t i = 0; i < LINK_MAX_SF; i++)       get(CS_SF,      i);
    for (uint8_t i = 0; i < TELEM_MAX_ALARMS; i++)  get(CS_TALARM,  i);
    for (uint8_t i = 0; i < LS_MAX; i++)            get(CS_LOGIC,   i);
    for (uint8_t i = 0; i < MIXL_MAX; i++)          get(CS_MIXL,    i);
    for (uint8_t i = 0; i < LINK_NUM_CHANNELS; i++) get(CS_CHANNEL, i);
    for (uint8_t i = 0; i < LINK_MAX_AXES; i++)     get(CS_CAL,     i);
    for (uint8_t i = 0; i < LINK_PANEL_SLOTS; i++)  get(CS_PANELIO, i);
    command(CMD_STREAM_RATE, FAST_HZ);
    requestProfileList();
}

void LinkClient::checkSynced() {
    _m.synced = _m.ok_global && _m.ok_sound && _m.ok_prof &&
                _m.ok_tm == ((1u << LINK_MAX_TIMERS) - 1) &&
                _m.ok_sf == ((1u << LINK_MAX_SF) - 1) &&
                _m.ok_ch == 0xFFFF && _m.ok_cal == 0xFFFF && _m.ok_pio == ((1u << LINK_PANEL_SLOTS) - 1);
}

const void* LinkClient::cacheFor(uint8_t s, uint8_t i, size_t& sz) {
    switch (s) {
        case CS_GLOBAL:  sz = sizeof _m.global; return &_m.global;
        case CS_SOUND:   sz = sizeof _m.sound;  return &_m.sound;
        case CS_PROFILE: sz = sizeof _m.prof;   return &_m.prof;
        case CS_TIMER:   if (i < LINK_MAX_TIMERS)   { sz = sizeof _m.tm[0];  return &_m.tm[i]; }  break;
        case CS_SF:      if (i < LINK_MAX_SF)       { sz = sizeof _m.sf[0];  return &_m.sf[i]; }  break;
        case CS_TALARM:  if (i < TELEM_MAX_ALARMS)  { sz = sizeof _m.talarm[0]; return &_m.talarm[i]; } break;
        case CS_LOGIC:   if (i < LS_MAX)            { sz = sizeof _m.ls[0]; return &_m.ls[i]; } break;
        case CS_MIXL:    if (i < MIXL_MAX)          { sz = sizeof _m.mixl[0]; return &_m.mixl[i]; } break;
        case CS_CAL:     if (i < LINK_MAX_AXES)     { sz = sizeof _m.cal[0]; return &_m.cal[i]; } break;
        case CS_PANELIO: if (i < LINK_PANEL_SLOTS)  { sz = sizeof _m.pio[0]; return &_m.pio[i]; } break;
        case CS_CHANNEL: if (i < LINK_NUM_CHANNELS) { sz = sizeof _m.ch[0];  return &_m.ch[i]; }  break;
    }
    return nullptr;
}

void LinkClient::applyCfg(uint8_t s, uint8_t i, const uint8_t* d, uint8_t n) {
    #define TAKE(dst, okflag_set) if (n == sizeof(dst)) { memcpy(&(dst), d, sizeof(dst)); okflag_set; bump(); }
    switch (s) {
        case CS_GLOBAL:  TAKE(_m.global, _m.ok_global = true); break;
        case CS_SOUND:   TAKE(_m.sound,  _m.ok_sound  = true); break;
        case CS_PROFILE: TAKE(_m.prof,   _m.ok_prof   = true); break;
        case CS_TIMER:   if (i < LINK_MAX_TIMERS)   { TAKE(_m.tm[i],  _m.ok_tm  |= (1u << i)); } break;
        case CS_SF:      if (i < LINK_MAX_SF)       { TAKE(_m.sf[i],  _m.ok_sf  |= (1u << i)); } break;
        case CS_TALARM:  if (i < TELEM_MAX_ALARMS)  { TAKE(_m.talarm[i], _m.ok_talarm |= (uint8_t)(1u << i)); } break;
        case CS_LOGIC:   if (i < LS_MAX)            { TAKE(_m.ls[i], _m.ok_ls |= (uint16_t)(1u << i)); } break;
        case CS_MIXL:    if (i < MIXL_MAX)          { TAKE(_m.mixl[i], _m.ok_mixl |= (uint16_t)(1u << i)); } break;
        case CS_CHANNEL: if (i < LINK_NUM_CHANNELS) { TAKE(_m.ch[i],  _m.ok_ch  |= (1u << i)); } break;
        case CS_CAL:     if (i < LINK_MAX_AXES)     { TAKE(_m.cal[i], _m.ok_cal |= (1u << i)); } break;
        case CS_PANELIO: if (i < LINK_PANEL_SLOTS)  { TAKE(_m.pio[i], _m.ok_pio |= (uint16_t)(1u << i)); } break;
    }
    #undef TAKE
    checkSynced();
}

// ── beérkező keretek ──────────────────────────────────────────────────────────
void LinkClient::complete() { _busy = false; }

void LinkClient::onFrame(const LinkFrame& f, uint32_t now) {
    _m.last_rx_ms = now;
    switch (f.type) {
    case MSG_HELLO: {
        if (f.len < sizeof(WireHello)) break;
        WireHello h; memcpy(&h, f.payload, sizeof h);
        _m.rp_fw = h.fw; _m.rp_cfg_version = h.cfg_version;
        _m.proto_mismatch = (h.proto != ANYTX_LINK_VERSION);
        // Csak új boot_id-ra szinkronizálunk újra (RP-újraindulás); az ismételt vagy
        // késve érkező válasz-HELLO ártalmatlan. HELLO-ra mi sosem válaszolunk.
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
            if (e.ev == EV_PROFILE) startSync();            // profilváltás: minden beállítás újraolvasása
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
                    if (a.code == ERR_BUSY) {                          // az RP tunnel-puffere tele: rövid várakozás után ugyanez újra, új seq-szel
                        Req r = _cur; complete(); enqueue(r, true); _hold_until = now + 15; _hold = true; break;
                    }
                    _tun_drop++;
                } else if (f.type == MSG_NAK) {
                    _m.err_count++;
                    // elutasított SET: töltsük vissza a valós értéket, hogy a cache ne hazudjon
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
        if (f.len == sizeof(WireProfItem)) {
            WireProfItem p; memcpy(&p, f.payload, sizeof p);
            if (p.index < MODEL_MAX_PROFILES) { _m.prof_list[p.index] = p; _m.prof_count = p.total < MODEL_MAX_PROFILES ? p.total : MODEL_MAX_PROFILES; bump(); }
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

// ── küldés / időzítés ─────────────────────────────────────────────────────────
void LinkClient::pump(uint32_t now) {
    if (_busy) {
        if (now - _sent_ms < REQ_TIMEOUT_MS) return;
        if (_cur.tries >= REQ_MAX_TRIES) {        // feladjuk
            _m.err_count++;
            Req r = _cur; _busy = false;
            // Eldobott GET: újra sorba. Eldobott SET: a cache már az ÚJ értéket tartja, ezért
            // annak aktuális tartalmával küldjük újra, így az RP előbb-utóbb mindig utolér.
            if (r.isGet) { enqueue(r); }
            else if (r.isSet) {
                size_t sz = 0; const void* c = cacheFor(r.section, r.index, sz);
                if (c) put(r.section, r.index, c, (uint8_t)sz);
            }
            return;
        }
        _cur.tries++; _sent_ms = now;
        sendFrame(_cur.type, _cur_seq, _cur.data, _cur.len);   // ugyanaz a seq: a SET idempotens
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
    if (!alive && _m.linked) {                    // elvesztettük az RP-t
        _m.hello_seen = false; _have_boot = false; _m.synced = false; _qn = 0; _busy = false;
    }
    _m.linked = alive && _m.hello_seen;

    if (!_m.hello_seen && now - _last_hello >= HELLO_MS) { _last_hello = now; sendHello(); }
    if (_m.hello_seen && now - _last_ping >= PING_MS)    { _last_ping = now; sendFrame(MSG_PING, 0, &now, sizeof now); }

    if (_m.hello_seen && !_m.proto_mismatch) pump(now);

    // Virtuális gombok: változáskor azonnal, lenyomott gombnál 250 ms-onként újra (a motor 1 s után elengedettnek veszi).
    // A tengelyek változáskor és 250 ms-onként mindig mennek (a motor újraindulása után is helyreálljon az állás).
    bool vaxChanged = !_vax_once || memcmp(_vax, _vax_sent, sizeof _vax) != 0;
    if (_m.linked && !_m.proto_mismatch && (_virt != _virt_sent || vaxChanged || now - _virt_ms >= 250)) {
        uint8_t p[2 + LINK_MAX_VAXIS]; p[0] = (uint8_t)_virt; p[1] = (uint8_t)(_virt >> 8); memcpy(p + 2, _vax, sizeof _vax);
        _virt_sent = _virt; memcpy(_vax_sent, _vax, sizeof _vax); _vax_once = true; _virt_ms = now;
        sendFrame(MSG_VIRT, 0, p, sizeof p);
    }
    if (!_m.linked) _vax_once = false;
}

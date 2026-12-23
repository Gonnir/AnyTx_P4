#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  TunnelBridge: the bridge between Wi-Fi (WebSocket) and the AnyTx link's MSG_TUNNEL message (Arduino-independent, tested on the host).
//
//  A browser speaks the AnyTxCompanion text protocol over the WebSocket; the bridge passes the lines to the RP2040 on the link,
//  and the answers back to the browser. The bridge CHECKS the login: the first message has to be `AUTH <key>`, otherwise
//  nothing gets through. The access key is random and can be seen on the panel; 60 s lockout after 5 wrong attempts.
//
//  Threads: the WebSocket callbacks (onConnect/onData/onDisconnect) may come from another thread, so they only touch the internal
//  state and the rings (under Lock) and send NOTHING. All sending/closing happens from poll(), on the main thread.
//
//  Security decisions:
//   - there is one logged-in client at a time; a new one arriving with the right key replaces the old one (half-closed connections should not lock anyone out);
//   - when the link breaks, pending (not yet sent) commands are deleted so that they are not executed later;
//   - the size and time of messages before the login are limited.
//
//  Local commands: after the login, lines starting with "U" (UGET, USET - the panel's own settings) are not sent to the
//  link but handed to the handler given with setLocal() on the main thread (poll), and its answer is sent back.
//  The protocol is request-answer: the client (the web page) waits for OK/ERR after every command, so a local answer
//  cannot overtake an engine answer still on its way.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "../app/link_client.h"

class TunnelBridge : public TunnelSink {
public:
    struct Port {                                   // abstract interface of the WebSocket server
        virtual bool send(uint32_t id, const uint8_t* d, size_t n) = 0;   // false: the client does not accept now (queue full) - again later
        virtual void close(uint32_t id) = 0;
        virtual ~Port() {}
    };
    struct Lock { virtual void lock() {} virtual void unlock() {} virtual ~Lock() {} };

    static const uint32_t AUTH_MS = 5000, IDLE_MS = 20000, LOCK_MS = 60000;
    static const uint8_t  MAX_FAILS = 5;

    void begin(LinkClient* link, const Model* model, Port* port, Lock* lock = nullptr) {
        _link = link; _m = model; _port = port; _lock = lock ? lock : &_nolock; _link->setTunnelSink(this);
    }
    // Handler of a local (panel-side) command: the line (without '\n') -> answer into out (with line ends), its length is the return value.
    typedef size_t (*LocalFn)(void* ctx, const char* line, char* out, size_t cap);
    void setLocal(LocalFn fn, void* ctx) { _lock->lock(); _lfn = fn; _lctx = ctx; _lock->unlock(); }
    void setKey(const char* key) {                  // key change: every connection is broken
        _lock->lock(); strncpy(_key, key ? key : "", sizeof _key - 1); _key[sizeof _key - 1] = 0;
        for (auto& c : _c) if (c.state) c.kill = true;
        _lock->unlock();
    }

    // ── WebSocket events (from any thread) ─────────────────────────────────
    void onConnect(uint32_t id, uint32_t now) {
        _lock->lock();
        Cl* c = slot(id, true);
        if (c) { *c = Cl{}; c->id = id; c->state = 1; c->t0 = c->last_rx = now; }
        else { Cl tmp{}; tmp.id = id; tmp.state = 1; tmp.kill = true; reject(tmp); }   // no free slot: closed immediately
        _lock->unlock();
    }
    void onDisconnect(uint32_t id) {
        _lock->lock();
        if (Cl* c = slot(id, false)) { if (c->state == 2 && !c->replaced) endSession(); *c = Cl{}; }
        _lock->unlock();
    }
    void onData(uint32_t id, const uint8_t* d, size_t n, uint32_t now) {
        _lock->lock();
        Cl* c = slot(id, false);
        if (c && !c->kill) {
            c->last_rx = now;
            if (c->state == 1) preAuth(*c, d, n, now);
            else if (c->state == 2) { if (!feedUp(d, n)) { c->kill = true; queueText(c->id, "ERR overflow\n", true); } }
        }
        _lock->unlock();
    }

    // ── main thread ───────────────────────────────────────────────────────────────
    void poll(uint32_t now) {
        _lock->lock();
        // expiries
        for (auto& c : _c) {
            if (!c.state || c.kill) continue;
            if (c.state == 1 && (uint32_t)(now - c.t0) > AUTH_MS) c.kill = true;
            if (c.state == 2 && (uint32_t)(now - c.last_rx) > IDLE_MS) { c.kill = true; }
        }
        // queued texts (AUTH answers, errors), then the closings
        for (auto& q : _pend) {
            if (!q.used) continue;
            if (q.n && !_port->send(q.id, (const uint8_t*)q.text, q.n)) continue;   // again later
            q.n = 0;
            if (q.close) _port->close(q.id);
            q.used = false;
        }
        for (auto& c : _c) {
            if (c.state && c.kill) { if (c.state == 2 && !c.replaced) endSession(); _port->close(c.id); c = Cl{}; }
        }
        Cl* a = authed();
        // local commands (the panel answers; without a link too)
        for (uint8_t i = 0; i < _lqn; i++) {
            static char out[600]; size_t k = _lfn ? _lfn(_lctx, _lq[i], out, sizeof out) : 0;
            if (!k) { const char* e = "ERR unknown command\n"; k = strlen(e); memcpy(out, e, k); }
            if (a && DNN - _dn_n >= k) { for (size_t j = 0; j < k; j++) { _dn[_dn_h] = (uint8_t)out[j]; _dn_h = (uint16_t)((_dn_h + 1) % DNN); } _dn_n = (uint16_t)(_dn_n + k); }
        }
        _lqn = 0;
        bool linked = _m->linked;
        // without a link there is nothing to forward, and pending commands cannot outlive the dropout
        if (!linked && _up_n) { _up_n = _up_h = _up_t = 0; _up_drop++; }
        // up: client -> link
        if (linked) {                                  // without a client too: the closing BYE has to reach the RP
            while (_up_n) {
                uint8_t tmp[LINK_TUNNEL_MAX * 2]; size_t k = _up_n < sizeof tmp ? _up_n : sizeof tmp;
                for (size_t i = 0; i < k; i++) tmp[i] = _up[(_up_t + i) % UPN];
                if (!_link->tunnelSend(tmp, k)) break;
                _up_t = (uint16_t)((_up_t + k) % UPN); _up_n = (uint16_t)(_up_n - k);
            }
        }
        // down: link -> client (one frame / poll: the WebSocket queue should not overflow)
        if (a) {
            if (_dn_n) {
                uint8_t tmp[1200]; size_t k = _dn_n < sizeof tmp ? _dn_n : sizeof tmp;
                for (size_t i = 0; i < k; i++) tmp[i] = _dn[(_dn_t + i) % DNN];
                if (_port->send(a->id, tmp, k)) { _dn_t = (uint16_t)((_dn_t + k) % DNN); _dn_n = (uint16_t)(_dn_n - k); }
            }
        } else { _dn_h = _dn_t = _dn_n = 0; }       // nobody to send to: late answers are dropped
        _lock->unlock();
    }

    // RP -> panel (from LinkClient::poll, on the main thread)
    void onTunnel(const uint8_t* d, uint8_t n) override {
        _lock->lock();
        if (authed()) {
            if (DNN - _dn_n >= n) { for (uint8_t i = 0; i < n; i++) { _dn[_dn_h] = d[i]; _dn_h = (uint16_t)((_dn_h + 1) % DNN); } _dn_n = (uint16_t)(_dn_n + n); }
            else _dn_drop++;
        }
        _lock->unlock();
    }

    bool     clientActive() { _lock->lock(); bool r = authed() != nullptr; _lock->unlock(); return r; }
    bool     locked(uint32_t now) const { return _fails >= MAX_FAILS && (int32_t)(now - _lock_until) < 0; }
    uint32_t dropsDown() const { return _dn_drop; }
    uint32_t dropsUp() const { return _up_drop; }
    uint32_t authFailures() const { return _total_fails; }

private:
    struct Cl { uint32_t id = 0; uint8_t state = 0; bool kill = false, replaced = false; uint32_t t0 = 0, last_rx = 0; char line[48] = {}; uint8_t n = 0; };
    struct Pend { bool used = false, close = false; uint32_t id = 0; char text[24] = {}; uint8_t n = 0; };
    enum { UPN = 1024, DNN = 8192 };
    Lock _nolock; LinkClient* _link = nullptr; const Model* _m = nullptr; Port* _port = nullptr; Lock* _lock = &_nolock;
    char _key[24] = {};
    Cl   _c[3]; Pend _pend[6];
    uint8_t _up[UPN]; uint16_t _up_h = 0, _up_t = 0, _up_n = 0; uint32_t _up_drop = 0;
    uint8_t _dn[DNN]; uint16_t _dn_h = 0, _dn_t = 0, _dn_n = 0; uint32_t _dn_drop = 0;
    uint8_t _fails = 0; uint32_t _lock_until = 0, _total_fails = 0;
    // sorting the lines going up: local ("U...") lines into _lq, the rest to the link
    char _ul[200] = {}; uint16_t _uln = 0; bool _ulraw = false;
    char _lq[4][200] = {}; uint8_t _lqn = 0;
    LocalFn _lfn = nullptr; void* _lctx = nullptr;

    Cl* slot(uint32_t id, bool free_one) {
        for (auto& c : _c) if (c.state && c.id == id) return &c;
        if (free_one) for (auto& c : _c) if (!c.state) return &c;
        return nullptr;
    }
    Cl* authed() { for (auto& c : _c) if (c.state == 2 && !c.kill) return &c; return nullptr; }
    void queueText(uint32_t id, const char* t, bool close) {
        for (auto& q : _pend) if (!q.used) { q.used = true; q.id = id; q.close = close; q.n = (uint8_t)strlen(t); memcpy(q.text, t, q.n); return; }
        // queue full: at least the closing should go
        for (auto& q : _pend) if (!q.close || q.id == id) { q.used = true; q.id = id; q.close = true; q.n = 0; return; }
    }
    void reject(const Cl& c) { queueText(c.id, "ERR busy\n", true); }
    bool upPush(const uint8_t* d, size_t n) {
        if ((size_t)(UPN - _up_n) < n) return false;
        for (size_t i = 0; i < n; i++) { _up[_up_h] = d[i]; _up_h = (uint16_t)((_up_h + 1) % UPN); }
        _up_n = (uint16_t)(_up_n + n); return true;
    }
    // Bytes from the logged-in client, line by line. A local command (first letter 'U', and there is a handler) is set aside,
    // everything else goes to the link unchanged. A line too long goes on raw (the engine decides about it).
    bool feedUp(const uint8_t* d, size_t n) {
        for (size_t i = 0; i < n; i++) {
            char ch = (char)d[i];
            if (_ulraw) { if (!upPush(d + i, 1)) return false; if (ch == '\n') _ulraw = false; continue; }
            if (ch != '\n') {
                if (_uln < sizeof _ul - 1) { _ul[_uln++] = ch; continue; }
                if (!upPush((const uint8_t*)_ul, _uln) || !upPush(d + i, 1)) return false;   // too long: on raw
                _uln = 0; _ulraw = true; continue;
            }
            size_t L = _uln; while (L && _ul[L - 1] == '\r') L--;
            if (_lfn && L && _ul[0] == 'U') {
                if (_lqn < 4) { memcpy(_lq[_lqn], _ul, L); _lq[_lqn][L] = 0; _lqn++; }
                _uln = 0; continue;
            }
            if (!upPush((const uint8_t*)_ul, _uln) || !upPush((const uint8_t*)"\n", 1)) return false;
            _uln = 0;
        }
        return true;
    }
    void endSession() {                            // the logged-in client is gone: the session on the RP side should close too
        _uln = 0; _ulraw = false; _lqn = 0;
        const char* b = "\nBYE\n"; upPush((const uint8_t*)b, 5);
        _dn_h = _dn_t = _dn_n = 0;
    }
    static bool eq(const char* a, const char* b) {        // constant-time comparison
        size_t la = strlen(a), lb = strlen(b); uint8_t d = (uint8_t)(la ^ lb);
        for (size_t i = 0; i < lb; i++) d |= (uint8_t)(a[i < la ? i : 0] ^ b[i]);
        return d == 0 && la > 0;
    }
    void preAuth(Cl& c, const uint8_t* d, size_t n, uint32_t now) {
        for (size_t i = 0; i < n; i++) {
            char ch = (char)d[i];
            if (ch == '\r') continue;
            if (ch != '\n') { if (c.n < sizeof c.line - 1) c.line[c.n++] = ch; else { c.kill = true; return; } continue; }
            c.line[c.n] = 0; c.n = 0;
            if (!c.line[0]) continue;                            // empty line (the client may send "\nHELLO\n" too)
            if (_fails >= MAX_FAILS && !locked(now)) _fails = 0;      // the lockout has expired
            if (locked(now)) { queueText(c.id, "ERR locked\n", true); c.kill = true; return; }
            if (!strncmp(c.line, "AUTH ", 5) && eq(c.line + 5, _key)) {
                _fails = 0;
                for (auto& o : _c) if (o.state == 2 && o.id != c.id) { queueText(o.id, "ERR replaced\n", true); o.kill = true; o.replaced = true; }
                c.state = 2; c.n = 0; queueText(c.id, "OK AUTH\n", false);
                _dn_h = _dn_t = _dn_n = 0;                               // late answers of the old session do not carry over
                // the rest of the line after the login is the rest of the message: passed on (the client may send HELLO right after AUTH)
                _uln = 0; _ulraw = false; _lqn = 0;
                if (i + 1 < n) feedUp(d + i + 1, n - i - 1);
                return;
            }
            _total_fails++;
            if (++_fails >= MAX_FAILS) _lock_until = now + LOCK_MS;
            queueText(c.id, "ERR key\n", true); c.kill = true; return;
        }
    }
};

#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  TunnelBridge: a Wi-Fi (WebSocket) és az AnyTx-link MSG_TUNNEL üzenete közti híd (Arduino-független, hoston tesztelt).
//
//  Egy böngésző a WebSocketen át beszél az AnyTxCompanion szöveges protokolljával; a híd a sorokat a linken az RP2040-nek
//  adja, a válaszokat pedig vissza a böngészőnek. A híd ELLENŐRZI a belépést: az első üzenet `AUTH <kulcs>` kell legyen, különben
//  nincs átjárás. A hozzáférési kulcs véletlen, a panelen látható; 5 hibás próba után 60 s zárolás.
//
//  Szálkezelés: a WebSocket-visszahívások (onConnect/onData/onDisconnect) egy másik szálból jöhetnek, ezért csak a belső
//  állapotot és a gyűrűket érintik (Lock alatt) és NEM küldenek semmit. Minden küldés/zárás a poll()-ból történik, a fő szálról.
//
//  Biztonsági döntések:
//   - egyszerre egy belépett kliens van; egy új, helyes kulccsal érkező leváltja a régit (a félig lezárt kapcsolatok ne zárjanak ki);
//   - a link megszakadásakor a függő (még el nem küldött) parancsok törlődnek, hogy később ne hajtódjanak végre;
//   - a belépés előtti üzenetek mérete és ideje korlátos.
//
//  Helyi parancsok: belépés után az "U"-val kezdődő sorokat (UGET, USET - a panel saját beállításai) nem a linkre
//  küldi, hanem a setLocal()-lal megadott kezelőnek adja a fő szálon (poll), és annak válaszát küldi vissza.
//  A protokoll kérés-válasz: a kliens (a weboldal) minden parancs után megvárja az OK/ERR-t, ezért a helyi válasz
//  nem előzhet meg egy még úton lévő motorválaszt.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "../app/link_client.h"

class TunnelBridge : public TunnelSink {
public:
    struct Port {                                   // a WebSocket-kiszolgáló elvont felülete
        virtual bool send(uint32_t id, const uint8_t* d, size_t n) = 0;   // false: a kliens most nem fogad (sor tele) - később újra
        virtual void close(uint32_t id) = 0;
        virtual ~Port() {}
    };
    struct Lock { virtual void lock() {} virtual void unlock() {} virtual ~Lock() {} };

    static const uint32_t AUTH_MS = 5000, IDLE_MS = 20000, LOCK_MS = 60000;
    static const uint8_t  MAX_FAILS = 5;

    void begin(LinkClient* link, const Model* model, Port* port, Lock* lock = nullptr) {
        _link = link; _m = model; _port = port; _lock = lock ? lock : &_nolock; _link->setTunnelSink(this);
    }
    // Helyi (panel-oldali) parancs kezelője: a sor ('\n' nélkül) -> válasz az out-ba (sorvégekkel), a hossza a visszatérési érték.
    typedef size_t (*LocalFn)(void* ctx, const char* line, char* out, size_t cap);
    void setLocal(LocalFn fn, void* ctx) { _lock->lock(); _lfn = fn; _lctx = ctx; _lock->unlock(); }
    void setKey(const char* key) {                  // kulcscsere: minden kapcsolat megszakad
        _lock->lock(); strncpy(_key, key ? key : "", sizeof _key - 1); _key[sizeof _key - 1] = 0;
        for (auto& c : _c) if (c.state) c.kill = true;
        _lock->unlock();
    }

    // ── WebSocket-események (bármely szálról) ─────────────────────────────────
    void onConnect(uint32_t id, uint32_t now) {
        _lock->lock();
        Cl* c = slot(id, true);
        if (c) { *c = Cl{}; c->id = id; c->state = 1; c->t0 = c->last_rx = now; }
        else { Cl tmp{}; tmp.id = id; tmp.state = 1; tmp.kill = true; reject(tmp); }   // nincs szabad hely: azonnali zárás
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

    // ── fő szál ───────────────────────────────────────────────────────────────
    void poll(uint32_t now) {
        _lock->lock();
        // lejáratok
        for (auto& c : _c) {
            if (!c.state || c.kill) continue;
            if (c.state == 1 && (uint32_t)(now - c.t0) > AUTH_MS) c.kill = true;
            if (c.state == 2 && (uint32_t)(now - c.last_rx) > IDLE_MS) { c.kill = true; }
        }
        // sorban álló szövegek (AUTH-válaszok, hibák), majd a lezárások
        for (auto& q : _pend) {
            if (!q.used) continue;
            if (q.n && !_port->send(q.id, (const uint8_t*)q.text, q.n)) continue;   // később újra
            q.n = 0;
            if (q.close) _port->close(q.id);
            q.used = false;
        }
        for (auto& c : _c) {
            if (c.state && c.kill) { if (c.state == 2 && !c.replaced) endSession(); _port->close(c.id); c = Cl{}; }
        }
        Cl* a = authed();
        // helyi parancsok (a panel válaszol; link nélkül is)
        for (uint8_t i = 0; i < _lqn; i++) {
            static char out[600]; size_t k = _lfn ? _lfn(_lctx, _lq[i], out, sizeof out) : 0;
            if (!k) { const char* e = "ERR unknown command\n"; k = strlen(e); memcpy(out, e, k); }
            if (a && DNN - _dn_n >= k) { for (size_t j = 0; j < k; j++) { _dn[_dn_h] = (uint8_t)out[j]; _dn_h = (uint16_t)((_dn_h + 1) % DNN); } _dn_n = (uint16_t)(_dn_n + k); }
        }
        _lqn = 0;
        bool linked = _m->linked;
        // link nélkül nincs mit továbbítani, és a függő parancsok nem élhetik túl a kimaradást
        if (!linked && _up_n) { _up_n = _up_h = _up_t = 0; _up_drop++; }
        // fel: kliens -> link
        if (linked) {                                  // kliens nélkül is: a záró BYE-nak el kell jutnia az RP-hez
            while (_up_n) {
                uint8_t tmp[LINK_TUNNEL_MAX * 2]; size_t k = _up_n < sizeof tmp ? _up_n : sizeof tmp;
                for (size_t i = 0; i < k; i++) tmp[i] = _up[(_up_t + i) % UPN];
                if (!_link->tunnelSend(tmp, k)) break;
                _up_t = (uint16_t)((_up_t + k) % UPN); _up_n = (uint16_t)(_up_n - k);
            }
        }
        // le: link -> kliens (egy keret / poll: a WebSocket-sor ne tolódjon el)
        if (a) {
            if (_dn_n) {
                uint8_t tmp[1200]; size_t k = _dn_n < sizeof tmp ? _dn_n : sizeof tmp;
                for (size_t i = 0; i < k; i++) tmp[i] = _dn[(_dn_t + i) % DNN];
                if (_port->send(a->id, tmp, k)) { _dn_t = (uint16_t)((_dn_t + k) % DNN); _dn_n = (uint16_t)(_dn_n - k); }
            }
        } else { _dn_h = _dn_t = _dn_n = 0; }       // nincs kinek: a késő válaszok eldobódnak
        _lock->unlock();
    }

    // RP -> panel (a LinkClient::poll-ból, a fő szálon)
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
    // felfelé menő sorok szétválogatása: a helyi ("U...") sorok a _lq-ba, a többi a linkre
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
        // sor tele: legalább a zárás menjen
        for (auto& q : _pend) if (!q.close || q.id == id) { q.used = true; q.id = id; q.close = true; q.n = 0; return; }
    }
    void reject(const Cl& c) { queueText(c.id, "ERR busy\n", true); }
    bool upPush(const uint8_t* d, size_t n) {
        if ((size_t)(UPN - _up_n) < n) return false;
        for (size_t i = 0; i < n; i++) { _up[_up_h] = d[i]; _up_h = (uint16_t)((_up_h + 1) % UPN); }
        _up_n = (uint16_t)(_up_n + n); return true;
    }
    // Bájtok a belépett klienstől: soronként. A helyi parancsot (az első betű 'U', és van kezelő) félreteszi,
    // minden mást változatlanul a linkre ad. Túl hosszú sor: nyersen megy tovább (a motor dönt róla).
    bool feedUp(const uint8_t* d, size_t n) {
        for (size_t i = 0; i < n; i++) {
            char ch = (char)d[i];
            if (_ulraw) { if (!upPush(d + i, 1)) return false; if (ch == '\n') _ulraw = false; continue; }
            if (ch != '\n') {
                if (_uln < sizeof _ul - 1) { _ul[_uln++] = ch; continue; }
                if (!upPush((const uint8_t*)_ul, _uln) || !upPush(d + i, 1)) return false;   // túl hosszú: nyersen tovább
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
    void endSession() {                            // a belépett kliens megszűnt: az RP-oldali munkamenet is záruljon
        _uln = 0; _ulraw = false; _lqn = 0;
        const char* b = "\nBYE\n"; upPush((const uint8_t*)b, 5);
        _dn_h = _dn_t = _dn_n = 0;
    }
    static bool eq(const char* a, const char* b) {        // időtartam-állandó összehasonlítás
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
            if (!c.line[0]) continue;                            // üres sor (a kliens "\nHELLO\n"-t is küldhet)
            if (_fails >= MAX_FAILS && !locked(now)) _fails = 0;      // a zárolás lejárt
            if (locked(now)) { queueText(c.id, "ERR locked\n", true); c.kill = true; return; }
            if (!strncmp(c.line, "AUTH ", 5) && eq(c.line + 5, _key)) {
                _fails = 0;
                for (auto& o : _c) if (o.state == 2 && o.id != c.id) { queueText(o.id, "ERR replaced\n", true); o.kill = true; o.replaced = true; }
                c.state = 2; c.n = 0; queueText(c.id, "OK AUTH\n", false);
                _dn_h = _dn_t = _dn_n = 0;                               // a régi munkamenet késő válaszai nem kerülnek át
                // a maradék sor a belépés után az üzenet többi része: továbbadjuk (a kliens az AUTH után közvetlenül HELLO-t küldhet)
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

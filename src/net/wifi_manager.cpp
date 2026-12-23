#include "../hw/log.h"
#include "wifi_manager.h"
#include "../hw/display.h"
#include "board_pins.h"
#include "companion_page.h"
#include <esp_random.h>

static const char KEY_ALPHABET[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";   // 32 jel, I/O/0/1 nélkül (nem téveszthető össze)

// ── lock ─────────────────────────────────────────────────────────────────────
void WifiManager::lock()   { if (_mx) xSemaphoreTakeRecursive(_mx, portMAX_DELAY); }
void WifiManager::unlock() { if (_mx) xSemaphoreGiveRecursive(_mx); }

// ── init ─────────────────────────────────────────────────────────────────────
void WifiManager::begin(LinkClient* link, const Model* model) {
    _mx = xSemaphoreCreateRecursiveMutex();
    _pref.begin("wifi", false);
    String k = _pref.getString("key", ""); String s = _pref.getString("ssid", ""); String p = _pref.getString("pass", "");
    _auto_off = _pref.getUChar("off", 15);
    strlcpy(_sta_ssid, s.c_str(), sizeof _sta_ssid); strlcpy(_sta_pass, p.c_str(), sizeof _sta_pass);
    if (k.length() == 8) strlcpy(_key, k.c_str(), sizeof _key); else genKey();
    uint64_t mac = ESP.getEfuseMac(); snprintf(_ap_ssid, sizeof _ap_ssid, "AnyTx-%02X%02X", (unsigned)((mac >> 32) & 0xFF), (unsigned)((mac >> 40) & 0xFF));
    _br.begin(link, model, this, this);
    _br.setKey(_key);
    _ws.onEvent([this](AsyncWebSocket*, AsyncWebSocketClient* c, AwsEventType t, void* arg, uint8_t* data, size_t len) { onWs(c, t, arg, data, len); });
    WiFi.persistent(false);                              // a hálózati beállításokat mi tároljuk, nem a WiFi-könyvtár
    WiFi.mode(WIFI_OFF);
}

void WifiManager::genKey() {
    for (int i = 0; i < 8; i++) _key[i] = KEY_ALPHABET[esp_random() & 31];
    _key[8] = 0; _pref.putString("key", _key);
}
void WifiManager::savePrefs() {
    _pref.putString("ssid", _sta_ssid); _pref.putString("pass", _sta_pass); _pref.putUChar("off", _auto_off);
}

// ── webszerver ───────────────────────────────────────────────────────────────
void WifiManager::startServer() {
    if (!_routes) {
        _routes = true;
        _srv.on("/", HTTP_GET, [](AsyncWebServerRequest* r) {
            AsyncWebServerResponse* resp = r->beginResponse(200, "text/html", COMPANION_PAGE_GZ, COMPANION_PAGE_GZ_LEN);
            resp->addHeader("Content-Encoding", "gzip"); resp->addHeader("Cache-Control", "no-store");
            r->send(resp);
        });
        _srv.on("/anytx-id", HTTP_GET, [](AsyncWebServerRequest* r) { r->send(200, "text/plain", "AnyTx panel 1"); });
        _srv.on("/favicon.ico", HTTP_GET, [](AsyncWebServerRequest* r) { r->send(204); });
        _srv.onNotFound([](AsyncWebServerRequest* r) { r->send(404, "text/plain", "Not found"); });
        _srv.addHandler(&_ws);
    }
    if (!_srv_up) { _srv.begin(); _srv_up = true; }
}
void WifiManager::stopServer() {
    _ws.closeAll();
    if (_srv_up) { _srv.end(); _srv_up = false; }
    if (_mdns_up) { MDNS.end(); _mdns_up = false; }
}

// ── üzemmód ──────────────────────────────────────────────────────────────────
void WifiManager::setMode(uint8_t m) {
    if (m > WIFI_M_STA) m = WIFI_M_OFF;
    if (m == _mode && (m == WIFI_M_OFF || _state != WIFI_S_FAILED)) return;
    _mode = m; applyMode();
}

#define WLOG(msg) Log.printf("[wifi] %s (internal heap %u, largest block %u)\n", msg, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL))
void WifiManager::applyMode() {
    WLOG("applyMode start");
    stopServer();
    _scanning = false; _nscan = 0;
    _t_start = _t_idle = millis();
    // Bármelyik WiFi.* hívás elindítja az ESP-Hosted kapcsolatot (C6), ezért a RAM-ellenőrzés mindent megelőz:
    // kevés belső RAM-mal a könyvtár assert-tel leállna. Így csak "Wi-Fi hiba" lesz, a távirányító fut tovább.
    // Csak az ELSŐ indításnál számít: utána a C6-kapcsolat már él, a nagy foglalásai (taszkok, pufferek) megtörténtek,
    // a mód- vagy hálózatváltás már nem kér ennyit. (Korábban minden váltásnál újra ellenőriztünk, és a már futó
    // kapcsolat saját foglalásai miatt a második próbálkozást hibásan elutasítottuk.)
    static bool s_hosted_started = false;
    _reclaim = _mode == WIFI_M_OFF ? 20 : 0; _t_reclaim = millis();
    if (_mode != WIFI_M_OFF) display_release_ram();              // a memória-ellenőrzés előtt
    if (_mode != WIFI_M_OFF && !s_hosted_started &&
        (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) < 12000 || heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < 40000)) {
        WLOG("not enough internal RAM for Wi-Fi"); _state = WIFI_S_FAILED; _no_ram = true; return;
    }
    if (_mode != WIFI_M_OFF) s_hosted_started = true;
    if (_no_ram && _mode == WIFI_M_OFF) { _state = WIFI_S_OFF; return; }   // el sem indult: nincs mit leállítani
    _no_ram = false;
    if (_mode == WIFI_M_OFF && WiFi.getMode() == WIFI_OFF) { _state = WIFI_S_OFF; return; }   // sosem indult: a C6-hoz nem nyúlunk
    // A Wi-Fi-t indulás után SOSEM kapcsoljuk ki teljesen (WIFI_OFF): az Arduino-könyvtár ilyenkor a C6-kapcsolatot
    // (ESP-Hosted) is lebontja, az újraépítéséhez pedig DMA-képes belső RAM kell, ami addigra elfogy ("sdmmc_card_init
    // failed" -> a Wi-Fi a következő újraindításig nem jön vissza). Ezért módváltásnál közvetlenül váltunk
    // AP <-> STA között, a "Ki" pedig egy nem csatlakozó, energiatakarékos kliensmód: a rádió nem ad, csak alszik.
    // Ahol a rádió a lap saját chipjében van (BOARD_WIFI_NATIVE, S3), a "Ki" teljes leállítás: a belső RAM felszabadul, és a
    // következő indítás előtt újra kell a memória-ellenőrzés.
    WiFi.scanDelete();
    WiFi.disconnect(false, false); WiFi.softAPdisconnect(false);
    if (_mode == WIFI_M_OFF && BOARD_WIFI_NATIVE) {
        WiFi.setAutoReconnect(false); WiFi.mode(WIFI_OFF); s_hosted_started = false;
        _state = WIFI_S_OFF; WLOG("radio stopped"); return;
    }
    if (_mode == WIFI_M_OFF) {
        WiFi.setAutoReconnect(false); WiFi.mode(WIFI_STA); WiFi.setSleep(WIFI_PS_MAX_MODEM);
        _state = WIFI_S_OFF; WLOG("radio idle (off)"); return;
    }
    WiFi.setSleep(WIFI_PS_MIN_MODEM);
    if (_mode == WIFI_M_AP) {
        WiFi.mode(WIFI_AP); WLOG("AP mode set");
        WiFi.setTxPower(WIFI_POWER_11dBm);               // pár méteres hatótáv elég; kevesebb zaj a 2,4 GHz-es ELRS-modulnak
        bool ok = WiFi.softAP(_ap_ssid, _key, 1, 0, 2);   // 1. csatorna, nem rejtett, legfeljebb 2 eszköz
        _state = ok ? WIFI_S_READY : WIFI_S_FAILED; WLOG(ok ? "softAP ok" : "softAP FAILED");
        if (ok) { startServer(); WLOG("server up"); if (MDNS.begin("anytx")) { MDNS.addService("http", "tcp", 80); _mdns_up = true; } }
        return;
    }
    // STA
    WiFi.mode(WIFI_STA); WLOG("STA mode set");
    WiFi.setTxPower(WIFI_POWER_11dBm);
    WiFi.setHostname("anytx");
    if (!_sta_ssid[0]) { _state = WIFI_S_FAILED; return; }  // még nincs kiválasztott hálózat: a UI kéri
    WiFi.setAutoReconnect(true);
    staBegin("connect");
    _state = WIFI_S_CONNECTING;
    startServer(); WLOG("server up");
}

void WifiManager::setStation(const char* ssid, const char* pass) {
    strlcpy(_sta_ssid, ssid ? ssid : "", sizeof _sta_ssid); strlcpy(_sta_pass, pass ? pass : "", sizeof _sta_pass);
    savePrefs();
    if (_mode == WIFI_M_STA) { _state = WIFI_S_OFF; applyMode(); }
}
void WifiManager::forgetStation() { _sta_ssid[0] = 0; _sta_pass[0] = 0; savePrefs(); if (_mode == WIFI_M_STA) applyMode(); }
void WifiManager::newKey() {
    genKey(); _br.setKey(_key);
    if (_mode == WIFI_M_AP) applyMode();                  // az AP jelszava is változik
}
void WifiManager::setAutoOffMin(uint8_t m) { _auto_off = m; savePrefs(); _t_idle = millis(); }

// ── keresés ──────────────────────────────────────────────────────────────────
void WifiManager::scanStart() {
    if (_mode != WIFI_M_STA || _scanning || _no_ram) return;
    _nscan = 0; _scanning = true; _t_scan = millis(); WiFi.scanNetworks(true, false);   // aszinkron, rejtett nélkül
}
bool WifiManager::scanBusy() { return _scanning; }
void WifiManager::collectScan() {
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) { if (millis() - _t_scan > 15000) { _scanning = false; WiFi.scanDelete(); } return; }
    _scanning = false; _nscan = 0;
    if (n > 0) {
        for (int i = 0; i < n && _nscan < 16; i++) {
            String s = WiFi.SSID(i); if (!s.length() || s.length() > 32) continue;
            int dup = -1; for (int j = 0; j < _nscan; j++) if (!strcmp(_scan[j].ssid, s.c_str())) dup = j;
            int8_t rs = (int8_t)WiFi.RSSI(i);
            if (dup >= 0) { if (rs > _scan[dup].rssi) _scan[dup].rssi = rs; continue; }
            strlcpy(_scan[_nscan].ssid, s.c_str(), sizeof _scan[0].ssid); _scan[_nscan].rssi = rs; _scan[_nscan].secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN; _nscan++;
        }
        for (int a = 0; a < _nscan; a++) for (int b = a + 1; b < _nscan; b++) if (_scan[b].rssi > _scan[a].rssi) { WifiScanItem t = _scan[a]; _scan[a] = _scan[b]; _scan[b] = t; }
    }
    WiFi.scanDelete();
}
bool WifiManager::scanItem(int i, WifiScanItem& it) { if (i < 0 || i >= _nscan) return false; it = _scan[i]; return true; }

// ── állapot ──────────────────────────────────────────────────────────────────
WifiStatus WifiManager::status() {
    WifiStatus s; s.mode = _mode; s.state = _state;
    strlcpy(s.key, _key, sizeof s.key); s.hasPass = _sta_pass[0] != 0; s.autoOffMin = _auto_off; s.autoOffCount = _auto_off_count;
    s.sessions = _br.clientActive() ? 1 : 0;
    if (_mode == WIFI_M_AP) { strlcpy(s.ssid, _ap_ssid, sizeof s.ssid); if (_state == WIFI_S_READY) { strlcpy(s.ip, WiFi.softAPIP().toString().c_str(), sizeof s.ip); s.stations = (uint8_t)WiFi.softAPgetStationNum(); } }
    else if (_mode == WIFI_M_STA) {
        strlcpy(s.ssid, _sta_ssid, sizeof s.ssid);
        if (_state == WIFI_S_READY) { strlcpy(s.ip, WiFi.localIP().toString().c_str(), sizeof s.ip); strlcpy(s.host, _mdns_up ? "anytx.local" : "", sizeof s.host); s.rssi = (int8_t)WiFi.RSSI(); }
    }
    if (_mode != WIFI_M_OFF && _auto_off && !s.sessions && s.stations == 0 && _state == WIFI_S_READY) {
        uint32_t el = (millis() - _t_idle) / 1000, lim = (uint32_t)_auto_off * 60; s.idleLeftS = (uint16_t)(el >= lim ? 0 : lim - el);
    }
    return s;
}

// Csatlakozási kísérlet a mentett hálózathoz. Az első bekapcsoláskor a C6-kapcsolat (ESP-Hosted) még épülhet, ilyenkor
// a WiFi.begin() elhasal, és az Arduino-könyvtár magától nem próbálja újra - ezért kellett eddig kétszer beírni a
// jelszót. A loop() 10 mp-enként újrapróbálja, amíg nem sikerül (a jelszót nem kell újra megadni).
void WifiManager::staBegin(const char* why) {
    _t_try = millis();
    wl_status_t r = WiFi.begin(_sta_ssid, _sta_pass[0] ? _sta_pass : nullptr);
    Log.printf("[wifi] %s '%s' (begin -> %d)\n", why, _sta_ssid, (int)r);
}

// ── fő ciklus ────────────────────────────────────────────────────────────────
void WifiManager::loop() {
    uint32_t now = millis();
    if (_reclaim && now - _t_reclaim >= 500) {               // a leállított taszkok memóriája késve szabadul fel, ezért több próba
        _t_reclaim = now; _reclaim--;
        if (display_reclaim_ram()) _reclaim = 0; else if (!_reclaim) WLOG("display stays in PSRAM");
    }
    if (_mode == WIFI_M_OFF || _no_ram) return;
    _br.poll(now);
    if (now - _t_clean > 1000) { _t_clean = now; _ws.cleanupClients(2); }
    if (_scanning) collectScan();
    if (_mode == WIFI_M_STA && _sta_ssid[0]) {
        bool up = WiFi.status() == WL_CONNECTED;
        if (up && _state != WIFI_S_READY) { _state = WIFI_S_READY; _t_idle = now; if (!_mdns_up && MDNS.begin("anytx")) { MDNS.addService("http", "tcp", 80); _mdns_up = true; } }
        else if (!up && _state == WIFI_S_READY) { _state = WIFI_S_CONNECTING; _t_start = now; }
        else if (!up && _state == WIFI_S_CONNECTING && now - _t_start > 20000) _state = WIFI_S_FAILED;     // marad a próbálkozás, de a UI jelzi
        else if (up && _state == WIFI_S_FAILED) _state = WIFI_S_READY;
        if (!up && now - _t_try > 10000) staBegin("retry");                                                      // nem sikerült: újra, a mentett jelszóval
    }
    // használaton kívül automatikusan kikapcsol (kliens vagy a hotspotra csatlakozott eszköz nélkül)
    bool used = _br.clientActive() || (_mode == WIFI_M_AP && WiFi.softAPgetStationNum() > 0);
    if (used) _t_idle = now;
    else if (_auto_off && _state == WIFI_S_READY && now - _t_idle > (uint32_t)_auto_off * 60000UL) { _auto_off_count++; _mode = WIFI_M_OFF; applyMode(); }
}

// ── WebSocket ────────────────────────────────────────────────────────────────
void WifiManager::onWs(AsyncWebSocketClient* c, AwsEventType t, void* arg, uint8_t* data, size_t len) {
    switch (t) {
        case WS_EVT_CONNECT:    _br.onConnect(c->id(), millis()); break;
        case WS_EVT_DISCONNECT: _br.onDisconnect(c->id()); break;
        case WS_EVT_DATA: {
            AwsFrameInfo* info = (AwsFrameInfo*)arg;
            if (info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT) _br.onData(c->id(), data, len, millis());
            break; }
        default: break;                                  // pong / hiba: a lejáratot a híd maga kezeli
    }
}
bool WifiManager::send(uint32_t id, const uint8_t* d, size_t n) {
    AsyncWebSocketClient* c = _ws.client(id);
    if (!c) return true;                                 // már nincs ilyen kliens: eldobjuk, nem várunk rá
    if (!c->canSend()) return false;                     // a WebSocket-sor tele: a híd később újrapróbálja
    c->text((const char*)d, n);
    return true;
}
void WifiManager::close(uint32_t id) { if (AsyncWebSocketClient* c = _ws.client(id)) c->close(); }

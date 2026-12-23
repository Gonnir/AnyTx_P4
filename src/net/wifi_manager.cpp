#include "../hw/log.h"
#include "wifi_manager.h"
#include "../hw/display.h"
#include "board_pins.h"
#include "companion_page.h"
#include <esp_random.h>

static const char KEY_ALPHABET[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";   // 32 characters, without I/O/0/1 (cannot be confused)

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
    WiFi.persistent(false);                              // we store the network settings, not the WiFi library
    WiFi.mode(WIFI_OFF);
}

void WifiManager::genKey() {
    for (int i = 0; i < 8; i++) _key[i] = KEY_ALPHABET[esp_random() & 31];
    _key[8] = 0; _pref.putString("key", _key);
}
void WifiManager::savePrefs() {
    _pref.putString("ssid", _sta_ssid); _pref.putString("pass", _sta_pass); _pref.putUChar("off", _auto_off);
}

// ── web server ───────────────────────────────────────────────────────────────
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

// ── mode ──────────────────────────────────────────────────────────────────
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
    // Any WiFi.* call starts the ESP-Hosted connection (C6), so the RAM check comes before everything:
    // with little internal RAM the library would stop with an assert. This way there is only a "Wi-Fi error" and the transmitter keeps running.
    // It matters only at the FIRST start: after that the C6 connection is alive and its large allocations (tasks, buffers) are done,
    // a change of mode or network does not request that much any more. (Earlier we checked again on every change, and wrongly
    // refused the second attempt because of the running connection's own allocations.)
    static bool s_hosted_started = false;
    _reclaim = _mode == WIFI_M_OFF ? 20 : 0; _t_reclaim = millis();
    if (_mode != WIFI_M_OFF) display_release_ram();              // before the memory check
    if (_mode != WIFI_M_OFF && !s_hosted_started &&
        (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) < 12000 || heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < 40000)) {
        WLOG("not enough internal RAM for Wi-Fi"); _state = WIFI_S_FAILED; _no_ram = true; return;
    }
    if (_mode != WIFI_M_OFF) s_hosted_started = true;
    if (_no_ram && _mode == WIFI_M_OFF) { _state = WIFI_S_OFF; return; }   // it never started: there is nothing to stop
    _no_ram = false;
    if (_mode == WIFI_M_OFF && WiFi.getMode() == WIFI_OFF) { _state = WIFI_S_OFF; return; }   // it never started: the C6 is not touched
    // After start-up Wi-Fi is NEVER switched off completely (WIFI_OFF): the Arduino library then also tears down the C6 connection
    // (ESP-Hosted), and rebuilding it needs DMA-capable internal RAM, which has run out by then ("sdmmc_card_init
    // failed" -> Wi-Fi does not come back until the next restart). So on a change of mode we switch directly
    // between AP <-> STA, and "Off" is a power-saving client mode that does not connect: the radio does not transmit, only sleeps.
    // Where the radio is in the board's own chip (BOARD_WIFI_NATIVE, S3), "Off" is a complete stop: the internal RAM is freed, and
    // the memory check is needed again before the next start.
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
        WiFi.setTxPower(WIFI_POWER_11dBm);               // a range of a few metres is enough; less noise for the 2.4 GHz ELRS module
        bool ok = WiFi.softAP(_ap_ssid, _key, 1, 0, 2);   // channel 1, not hidden, at most 2 devices
        _state = ok ? WIFI_S_READY : WIFI_S_FAILED; WLOG(ok ? "softAP ok" : "softAP FAILED");
        if (ok) { startServer(); WLOG("server up"); if (MDNS.begin("anytx")) { MDNS.addService("http", "tcp", 80); _mdns_up = true; } }
        return;
    }
    // STA
    WiFi.mode(WIFI_STA); WLOG("STA mode set");
    WiFi.setTxPower(WIFI_POWER_11dBm);
    WiFi.setHostname("anytx");
    if (!_sta_ssid[0]) { _state = WIFI_S_FAILED; return; }  // no network chosen yet: the UI asks for it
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
    if (_mode == WIFI_M_AP) applyMode();                  // the AP's password changes too
}
void WifiManager::setAutoOffMin(uint8_t m) { _auto_off = m; savePrefs(); _t_idle = millis(); }

// ── search ──────────────────────────────────────────────────────────────────
void WifiManager::scanStart() {
    if (_mode != WIFI_M_STA || _scanning || _no_ram) return;
    _nscan = 0; _scanning = true; _t_scan = millis(); WiFi.scanNetworks(true, false);   // asynchronous, without hidden ones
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

// ── state ──────────────────────────────────────────────────────────────────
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

// An attempt to connect to the saved network. At the first switch-on the C6 connection (ESP-Hosted) may still be building up; then
// WiFi.begin() fails and the Arduino library does not try again by itself - this is why the password had to be entered
// twice until now. loop() retries every 10 s until it succeeds (the password does not have to be entered again).
void WifiManager::staBegin(const char* why) {
    _t_try = millis();
    wl_status_t r = WiFi.begin(_sta_ssid, _sta_pass[0] ? _sta_pass : nullptr);
    Log.printf("[wifi] %s '%s' (begin -> %d)\n", why, _sta_ssid, (int)r);
}

// ── main loop ────────────────────────────────────────────────────────────────
void WifiManager::loop() {
    uint32_t now = millis();
    if (_reclaim && now - _t_reclaim >= 500) {               // the memory of the stopped tasks is freed late, hence several attempts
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
        else if (!up && _state == WIFI_S_CONNECTING && now - _t_start > 20000) _state = WIFI_S_FAILED;     // it keeps trying, but the UI shows it
        else if (up && _state == WIFI_S_FAILED) _state = WIFI_S_READY;
        if (!up && now - _t_try > 10000) staBegin("retry");                                                      // failed: again, with the saved password
    }
    // switches off automatically when unused (no client and no device connected to the hotspot)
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
        default: break;                                  // pong / error: the bridge handles the expiry itself
    }
}
bool WifiManager::send(uint32_t id, const uint8_t* d, size_t n) {
    AsyncWebSocketClient* c = _ws.client(id);
    if (!c) return true;                                 // there is no such client any more: dropped, we do not wait for it
    if (!c->canSend()) return false;                     // the WebSocket queue is full: the bridge tries again later
    c->text((const char*)d, n);
    return true;
}
void WifiManager::close(uint32_t id) { if (AsyncWebSocketClient* c = _ws.client(id)) c->close(); }

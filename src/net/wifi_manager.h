#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  WifiManager (ESP32-S3): hotspot or home network + web server + WebSocket, connected to the AnyTx link through TunnelBridge.
//
//  - OFF by default, and after every restart too (we do not disturb the 2.4 GHz ELRS module unnoticed).
//  - AP: "AnyTx-XXXX" network, WPA2, its password is the access key (random, shown on the panel, replaceable), max. 2 devices, reduced power.
//  - STA: connects to the given network; reachable at its IP address and as anytx.local.
//  - http://<address>/ serves the AnyTxCompanion page (embedded in the firmware), ws://<address>/ws the Companion protocol.
//  - Automatic switch-off if nobody uses it (15 minutes by default).
// ═══════════════════════════════════════════════════════════════════════════════
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <ESPAsyncWebServer.h>
#include "wifi_ctl.h"
#include "tunnel_bridge.h"

class WifiManager : public WifiCtl, public TunnelBridge::Port, public TunnelBridge::Lock {
public:
    void setLocalCmd(TunnelBridge::LocalFn fn, void* ctx) { _br.setLocal(fn, ctx); }   // the panel's own commands (UGET / USET)
    void begin(LinkClient* link, const Model* model);
    void loop();                                         // in every loop()

    // WifiCtl
    void setMode(uint8_t mode) override;
    WifiStatus status() override;
    void scanStart() override;
    bool scanBusy() override;
    int  scanCount() override { return _nscan; }
    bool scanItem(int i, WifiScanItem& it) override;
    void setStation(const char* ssid, const char* pass) override;
    const char* stationSsid() override { return _sta_ssid; }
    void forgetStation() override;
    void newKey() override;
    void setAutoOffMin(uint8_t minutes) override;

    // TunnelBridge::Port / Lock
    bool send(uint32_t id, const uint8_t* d, size_t n) override;
    void close(uint32_t id) override;
    void lock() override;
    void unlock() override;

private:
    Preferences _pref;
    AsyncWebServer _srv{80};
    AsyncWebSocket _ws{"/ws"};
    TunnelBridge _br;
    SemaphoreHandle_t _mx = nullptr;

    uint8_t _mode = WIFI_M_OFF, _state = WIFI_S_OFF;
    char _key[12] = {}, _sta_ssid[33] = {}, _sta_pass[65] = {}, _ap_ssid[16] = {};
    uint8_t _auto_off = 15, _auto_off_count = 0;
    uint32_t _t_start = 0, _t_idle = 0, _t_clean = 0, _t_scan = 0, _t_try = 0;   // _t_try: the last connection attempt
    bool _routes = false, _srv_up = false, _mdns_up = false;
    WifiScanItem _scan[16]; int _nscan = 0; bool _scanning = false;

    void applyMode();
    uint8_t _reclaim = 0; uint32_t _t_reclaim = 0;   // attempts left: the display asks for its fast memory back
    void staBegin(const char* why);
    bool _no_ram = false;          // the RAM check did not let it start: the C6 (WiFi.*) is not touched
    void startServer();
    void stopServer();
    void genKey();
    void savePrefs();
    void onWs(AsyncWebSocketClient* c, AwsEventType t, void* arg, uint8_t* data, size_t len);
    void collectScan();
};

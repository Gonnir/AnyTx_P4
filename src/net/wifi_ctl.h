#pragma once
// Interface of the panel's Wi-Fi control towards the UI (Arduino-independent: the simulator provides a FakeWifi, the firmware the WifiManager).
#include <stdint.h>

enum WifiMode : uint8_t { WIFI_M_OFF = 0, WIFI_M_AP = 1, WIFI_M_STA = 2 };
enum WifiState : uint8_t { WIFI_S_OFF = 0, WIFI_S_STARTING = 1, WIFI_S_READY = 2, WIFI_S_CONNECTING = 3, WIFI_S_FAILED = 4 };

struct WifiStatus {
    uint8_t mode = WIFI_M_OFF;       // requested mode
    uint8_t state = WIFI_S_OFF;
    char    ssid[33] = {};           // AP: the panel's network; STA: the chosen network
    char    ip[16] = {};             // as soon as it is there
    char    host[24] = {};           // e.g. "anytx.local" (STA, if connected)
    char    key[12] = {};            // access key (also the AP's WPA2 password)
    uint8_t sessions = 0;            // logged-in companion sessions (0/1)
    uint8_t stations = 0;            // devices connected to the AP
    int8_t  rssi = 0;                // STA: signal strength in dBm
    bool    hasPass = false;         // there is a saved network password
    uint8_t autoOffMin = 0;          // 0 = never
    uint16_t idleLeftS = 0;          // seconds until automatic switch-off (0 = not counting)
    uint8_t autoOffCount = 0;        // how many times it switched itself off (the UI signals based on this)
};
struct WifiScanItem { char ssid[33] = {}; int8_t rssi = 0; bool secure = true; };

class WifiCtl {
public:
    virtual ~WifiCtl() {}
    virtual void setMode(uint8_t mode) = 0;             // Wi-Fi on/off; always OFF on a restart (not persistent)
    virtual WifiStatus status() = 0;
    virtual void scanStart() = 0;
    virtual bool scanBusy() = 0;
    virtual int  scanCount() = 0;
    virtual bool scanItem(int i, WifiScanItem& it) = 0;
    virtual void setStation(const char* ssid, const char* pass) = 0;   // saves it; reconnects in STA mode
    virtual const char* stationSsid() = 0;
    virtual void forgetStation() = 0;
    virtual void newKey() = 0;                          // new access key: every connection is broken
    virtual void setAutoOffMin(uint8_t minutes) = 0;
};

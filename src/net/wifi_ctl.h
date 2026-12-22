#pragma once
// A panel Wi-Fi-vezérlésének felülete a UI felé (Arduino-független: a szimulátor egy FakeWifi-t, a firmware a WifiManager-t adja).
#include <stdint.h>

enum WifiMode : uint8_t { WIFI_M_OFF = 0, WIFI_M_AP = 1, WIFI_M_STA = 2 };
enum WifiState : uint8_t { WIFI_S_OFF = 0, WIFI_S_STARTING = 1, WIFI_S_READY = 2, WIFI_S_CONNECTING = 3, WIFI_S_FAILED = 4 };

struct WifiStatus {
    uint8_t mode = WIFI_M_OFF;       // kért üzemmód
    uint8_t state = WIFI_S_OFF;
    char    ssid[33] = {};           // AP: a panel hálózata; STA: a kiválasztott hálózat
    char    ip[16] = {};             // amint megvan
    char    host[24] = {};           // pl. "anytx.local" (STA, ha csatlakozott)
    char    key[12] = {};            // hozzáférési kulcs (egyben az AP WPA2-jelszava)
    uint8_t sessions = 0;            // belépett companion-munkamenetek (0/1)
    uint8_t stations = 0;            // az AP-hoz csatlakozott eszközök
    int8_t  rssi = 0;                // STA: jelerősség dBm
    bool    hasPass = false;         // van elmentett hálózati jelszó
    uint8_t autoOffMin = 0;          // 0 = soha
    uint16_t idleLeftS = 0;          // másodperc az automatikus kikapcsolásig (0 = nem számol)
    uint8_t autoOffCount = 0;        // hányszor kapcsolt ki magától (a UI ebből jelez)
};
struct WifiScanItem { char ssid[33] = {}; int8_t rssi = 0; bool secure = true; };

class WifiCtl {
public:
    virtual ~WifiCtl() {}
    virtual void setMode(uint8_t mode) = 0;             // Wi-Fi be/ki; újraindításkor mindig KI (nem perzisztens)
    virtual WifiStatus status() = 0;
    virtual void scanStart() = 0;
    virtual bool scanBusy() = 0;
    virtual int  scanCount() = 0;
    virtual bool scanItem(int i, WifiScanItem& it) = 0;
    virtual void setStation(const char* ssid, const char* pass) = 0;   // elmenti; STA módban újracsatlakozik
    virtual const char* stationSsid() = 0;
    virtual void forgetStation() = 0;
    virtual void newKey() = 0;                          // új hozzáférési kulcs: minden kapcsolat megszakad
    virtual void setAutoOffMin(uint8_t minutes) = 0;
};

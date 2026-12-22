#pragma once
// A panel Wi-Fi-jének szimulált vezérlője (a szimulátorhoz és a tesztekhez): ugyanaz a felület, mint a WifiManager-é.
#include "../src/net/wifi_ctl.h"
#include <string>
#include <vector>
#include <string.h>

struct FakeWifi : WifiCtl {
    uint8_t mode = WIFI_M_OFF, state = WIFI_S_OFF, sessions = 0, stations = 0, autoOff = 15, autoOffCount = 0;
    std::string key = "7K3M9QXB", staSsid, staPass; int newKeys = 0, scans = 0, scanBusyPolls = 0, forgets = 0;
    std::vector<WifiScanItem> found; bool ready = true; uint16_t idleLeft = 0;
    FakeWifi() {
        auto add = [&](const char* s, int r, bool sec) { WifiScanItem it; strncpy(it.ssid, s, 32); it.rssi = (int8_t)r; it.secure = sec; found.push_back(it); };
        add("HomeNet", -48, true); add("Cafe Guest", -63, false); add("Neighbour 2.4", -81, true);
    }
    void setMode(uint8_t m) override { mode = m; state = m == WIFI_M_OFF ? WIFI_S_OFF : (m == WIFI_M_STA && staSsid.empty() ? WIFI_S_FAILED : (ready ? WIFI_S_READY : WIFI_S_STARTING)); }
    WifiStatus status() override {
        WifiStatus s; s.mode = mode; s.state = state; strncpy(s.key, key.c_str(), 11); s.hasPass = !staPass.empty(); s.autoOffMin = autoOff; s.autoOffCount = autoOffCount;
        s.sessions = sessions; s.stations = stations; s.idleLeftS = idleLeft;
        if (mode == WIFI_M_AP) { strcpy(s.ssid, "AnyTx-4F2A"); if (state == WIFI_S_READY) strcpy(s.ip, "192.168.4.1"); }
        if (mode == WIFI_M_STA) { strncpy(s.ssid, staSsid.c_str(), 32); if (state == WIFI_S_READY) { strcpy(s.ip, "192.168.1.23"); strcpy(s.host, "anytx.local"); s.rssi = -52; } }
        return s;
    }
    void scanStart() override { scans++; scanBusyPolls = 3; }
    bool scanBusy() override { if (scanBusyPolls > 0) { scanBusyPolls--; return true; } return false; }
    int  scanCount() override { return scanBusyPolls > 0 ? 0 : (int)found.size(); }
    bool scanItem(int i, WifiScanItem& it) override { if (i < 0 || i >= (int)found.size()) return false; it = found[i]; return true; }
    void setStation(const char* ssid, const char* pass) override { staSsid = ssid; staPass = pass; if (mode == WIFI_M_STA) state = WIFI_S_READY; }
    const char* stationSsid() override { return staSsid.c_str(); }
    void forgetStation() override { staSsid.clear(); staPass.clear(); forgets++; }
    void newKey() override { newKeys++; key = "N3WK3Y22"; }
    void setAutoOffMin(uint8_t m) override { autoOff = m; }
};

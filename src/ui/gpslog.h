#pragma once
// A modell utolsó GPS-pozíciója ("Find model") és a repülési napló (CSV az SD-kártyára).
// A kijelző oldalán fut: a motor 200 ms-onként küldi a telemetriát (MSG_TELEM), ebből:
//  - az utolsó érvényes GPS-pozíció (műholdak > 0, nem 0,0) folyamatosan frissül, és fájlba is kerül
//    (<root>/lastpos.txt), így újraindítás után is megvan, ha a modell lezuhant és elhallgatott;
//  - a napló a beállítás szerint (PanelPrefs.log_*) <root>/logs/<modell>-NNN.csv fájlba ír.
#include <stdint.h>
#include <stddef.h>
#include "../app/model.h"
#include "../app/panel_prefs.h"

namespace ui {

struct LastPos {
    bool     valid = false;
    int32_t  lat = 0, lon = 0;        // 1e-7 fok
    int16_t  galt_m = 0;
    uint16_t gspd_dkmh = 0;
    uint8_t  sats = 0;
    uint32_t seen_ms = 0;             // mikor jött utoljára (lv_tick); 0 + from_file = újraindítás előtti
    bool     from_file = false;       // a fájlból töltve (az előző bekapcsolásból)
    bool     live = false;            // most is friss
    char     model[24] = "";
};

void gpslog_begin(const char* root, const PanelPrefs* prefs);   // a mappa (SD: /anytx), betölti az utolsó pozíciót
void gpslog_tick(const Model& m, uint32_t now_ms);              // ~30 Hz-en (ui::update)
const LastPos& gpslog_last();
bool        gpslog_logging();
const char* gpslog_file();                                      // az épp írt napló neve ("" ha nem ír)
uint32_t    gpslog_lines();                                     // az épp írt napló sorai
// Térképes link a QR-kódhoz / megosztáshoz: https://maps.google.com/?q=47.5012345,19.0402030
const char* gps_map_url(int32_t lat, int32_t lon, char* b, size_t n);
const char* gps_coord_text(int32_t v, bool lat, char* b, size_t n);   // "47.50123° N"
const char* gps_age_text(const LastPos& p, uint32_t now_ms, char* b, size_t n);  // "live", "12 s ago", "before restart"
void        gpslog_flush();                                     // a napló lezárása (újraindítás előtt)

} // namespace ui

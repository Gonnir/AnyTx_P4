#pragma once
// The model's last GPS position ("Find model") and the flight log (CSV to the SD card).
// Runs on the display side: the engine sends the telemetry every 200 ms (MSG_TELEM), and from that:
//  - the last valid GPS position (satellites > 0, not 0,0) is updated continuously and goes into a file too
//    (<root>/lastpos.txt), so it is there after a restart as well if the model crashed and went silent;
//  - the log is written according to the settings (PanelPrefs.log_*) to the file <root>/logs/<model>-NNN.csv.
#include <stdint.h>
#include <stddef.h>
#include "../app/model.h"
#include "../app/panel_prefs.h"

namespace ui {

struct LastPos {
    bool     valid = false;
    int32_t  lat = 0, lon = 0;        // 1e-7 degrees
    int16_t  galt_m = 0;
    uint16_t gspd_dkmh = 0;
    uint8_t  sats = 0;
    uint32_t seen_ms = 0;             // when it last arrived (lv_tick); 0 + from_file = from before the restart
    bool     from_file = false;       // loaded from the file (from the previous power-on)
    bool     live = false;            // fresh right now
    char     model[24] = "";
};

void gpslog_begin(const char* root, const PanelPrefs* prefs);   // the folder (SD: /anytx), loads the last position
void gpslog_tick(const Model& m, uint32_t now_ms);              // ~30 Hz-en (ui::update)
const LastPos& gpslog_last();
bool        gpslog_logging();
const char* gpslog_file();                                      // name of the log being written ("" if not writing)
uint32_t    gpslog_lines();                                     // rows of the log being written
// Map link for the QR code / sharing: https://maps.google.com/?q=47.5012345,19.0402030
const char* gps_map_url(int32_t lat, int32_t lon, char* b, size_t n);
const char* gps_coord_text(int32_t v, bool lat, char* b, size_t n);   // "47.50123° N"
const char* gps_age_text(const LastPos& p, uint32_t now_ms, char* b, size_t n);  // "live", "12 s ago", "before restart"
void        gpslog_flush();                                     // closing the log (before a restart)

} // namespace ui

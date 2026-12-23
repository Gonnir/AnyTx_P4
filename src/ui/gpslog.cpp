#include "gpslog.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>

namespace ui {

namespace {
char             g_root[128] = "";
const PanelPrefs* g_prefs = nullptr;
LastPos          g_last;
uint32_t         g_lastSave = 0; bool g_dirty = false; bool g_wasLive = false;
// log
FILE*            g_log = nullptr; char g_logName[96] = ""; uint32_t g_logStart = 0, g_logNext = 0, g_logFlush = 0, g_logOffSince = 0, g_lines = 0;

void save_last() {
    if (!g_root[0] || !g_last.valid) return;
    char p[160]; snprintf(p, sizeof p, "%s/lastpos.txt", g_root);
    FILE* f = fopen(p, "w"); if (!f) return;
    fprintf(f, "%ld %ld %d %u %u %s\n", (long)g_last.lat, (long)g_last.lon, g_last.galt_m, g_last.sats, g_last.gspd_dkmh, g_last.model[0] ? g_last.model : "-");
    fclose(f); g_dirty = false;
}
void load_last() {
    char p[160]; snprintf(p, sizeof p, "%s/lastpos.txt", g_root);
    FILE* f = fopen(p, "r"); if (!f) return;
    long la = 0, lo = 0; int alt = 0; unsigned sats = 0, sp = 0; char nm[24] = "", line[128] = ""; int used = 0;
    if (!fgets(line, sizeof line, f)) line[0] = 0;
    if (sscanf(line, "%ld %ld %d %u %u %n", &la, &lo, &alt, &sats, &sp, &used) >= 5 && used > 0) {      // the name is the rest of the line (may contain spaces)
        snprintf(nm, sizeof nm, "%s", line + used); for (char* c = nm; *c; c++) if (*c == '\n' || *c == '\r') *c = 0;
    } else used = -1;
    if (used >= 0 && la >= -900000000L && la <= 900000000L && lo >= -1800000000L && lo <= 1800000000L && (la || lo)) {
        g_last.valid = true; g_last.lat = (int32_t)la; g_last.lon = (int32_t)lo; g_last.galt_m = (int16_t)alt; g_last.sats = (uint8_t)sats;
        g_last.gspd_dkmh = (uint16_t)sp; g_last.from_file = true; g_last.seen_ms = 0; g_last.live = false;
        snprintf(g_last.model, sizeof g_last.model, "%s", strcmp(nm, "-") ? nm : "");
    }
    fclose(f);
}

void safe_name(const char* in, char* out, size_t n) {
    size_t k = 0;
    for (const char* c = in; *c && k + 1 < n; c++) {
        char ch = *c;
        out[k++] = ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_') ? ch : '_';
    }
    out[k] = 0;
    if (!k) snprintf(out, n, "model");
}
void log_open(const Model& m, uint32_t now) {
    char dir[160]; snprintf(dir, sizeof dir, "%s/logs", g_root); mkdir(dir, 0775);
    char base[32]; safe_name(m.slow.prof_name, base, sizeof base);
    int maxn = 0; size_t bl = strlen(base);                       // the next number: <model>-NNN.csv
    if (DIR* d = opendir(dir)) {
        while (struct dirent* e = readdir(d)) if (!strncmp(e->d_name, base, bl) && e->d_name[bl] == '-') { int x = atoi(e->d_name + bl + 1); if (x > maxn) maxn = x; }
        closedir(d);
    }
    snprintf(g_logName, sizeof g_logName, "%s-%03d.csv", base, maxn + 1);
    char p[260]; snprintf(p, sizeof p, "%s/%s", dir, g_logName);
    g_log = fopen(p, "w");
    if (!g_log) { g_logName[0] = 0; return; }
    fprintf(g_log, "time_s,lat,lon,gps_alt_m,gps_speed_kmh,heading_deg,sats,batt_V,curr_A,used_mAh,batt_pct,alt_m,vspeed_mps,"
                   "pitch_deg,roll_deg,yaw_deg,air_kmh,lq,rssi_dBm,snr_dB,flight_mode");
    for (int i = 0; i < 16; i++) fprintf(g_log, ",ch%d", i + 1);
    fputc('\n', g_log);
    g_logStart = now; g_logNext = now; g_logFlush = now; g_lines = 0;
}
void log_close() { if (g_log) { fclose(g_log); g_log = nullptr; } g_logName[0] = 0; g_lines = 0; }
void fx(FILE* f, bool ok, int32_t v, int dec) {                   // fixed decimals, empty field if there is no fresh data
    if (!ok) { fputc(',', f); return; }
    if (!dec) { fprintf(f, ",%ld", (long)v); return; }
    long d = dec == 1 ? 10 : dec == 2 ? 100 : 10000000L, a = v < 0 ? -(long)v : v;
    fprintf(f, ",%s%ld.%0*ld", v < 0 ? "-" : "", a / d, dec, a % d);
}
void log_row(const Model& m, uint32_t now) {
    const WireTelem& t = m.telem; uint8_t fr = m.have_telem ? t.fresh : 0;
    bool gps = fr & TG_GPS, bat = fr & TG_BAT, baro = fr & TG_BARO, var = fr & TG_VARIO, att = fr & TG_ATT, asp = fr & TG_AIR, lnk = fr & TG_LINK, fm = fr & TG_FMODE;
    uint32_t ds = (now - g_logStart) / 100;
    fprintf(g_log, "%lu.%lu", (unsigned long)(ds / 10), (unsigned long)(ds % 10));
    fx(g_log, gps, t.lat, 7); fx(g_log, gps, t.lon, 7); fx(g_log, gps, t.galt_m, 0); fx(g_log, gps, t.gspd_dkmh, 1); fx(g_log, gps, t.hdg_cdeg / 10, 1); fx(g_log, gps, t.sats, 0);
    fx(g_log, bat, t.volt_dv, 1); fx(g_log, bat, t.curr_da, 1); fx(g_log, bat, (int32_t)t.used_mah, 0); fx(g_log, bat, t.bat_pct, 0);
    fx(g_log, baro, t.balt_dm, 1); fx(g_log, var, t.vspd_cms / 10, 1);
    fx(g_log, att, t.pitch_dd, 1); fx(g_log, att, t.roll_dd, 1); fx(g_log, att, t.yaw_dd, 1); fx(g_log, asp, t.aspd_dkmh, 1);
    fx(g_log, lnk, t.lq, 0); fx(g_log, lnk, t.rssi, 0); fx(g_log, lnk, t.snr, 0);
    if (fm) { char b[13]; memcpy(b, t.fmode, 12); b[12] = 0; for (char* c = b; *c; c++) if (*c == ',' || *c == '"' || *c < 32) *c = ' '; fprintf(g_log, ",%s", b); } else fputc(',', g_log);
    for (int i = 0; i < 16; i++) fprintf(g_log, ",%d", m.have_fast ? ((int)m.fast.ch[i] - 992) * 100 / 819 : 0);
    fputc('\n', g_log); g_lines++;
}
} // namespace

void gpslog_begin(const char* root, const PanelPrefs* prefs) {
    snprintf(g_root, sizeof g_root, "%s", root ? root : ""); g_prefs = prefs;
    g_last = LastPos{};
    if (g_root[0]) load_last();
}

void gpslog_tick(const Model& m, uint32_t now) {
    // ── the last position ──
    const WireTelem& t = m.telem;
    bool live = m.have_telem && (t.fresh & TG_GPS) && t.sats > 0 && (t.lat || t.lon);
    if (live) {
        bool moved = !g_last.valid || g_last.lat != t.lat || g_last.lon != t.lon;
        g_last.valid = true; g_last.lat = t.lat; g_last.lon = t.lon; g_last.galt_m = t.galt_m; g_last.sats = t.sats; g_last.gspd_dkmh = t.gspd_dkmh;
        g_last.seen_ms = now ? now : 1; g_last.from_file = false;
        if (m.slow.prof_name[0]) snprintf(g_last.model, sizeof g_last.model, "%s", m.slow.prof_name);
        if (moved) g_dirty = true;
        if (g_dirty && now - g_lastSave >= 10000) { g_lastSave = now; save_last(); }
    } else if (g_wasLive && g_dirty) { g_lastSave = now; save_last(); }        // the signal has just been lost: save immediately
    g_last.live = live; g_wasLive = live;

    // ── log ──
    if (!g_prefs || !g_root[0]) return;
    bool want = false;
    if (g_prefs->log_mode == 1) want = m.have_telem && (t.fresh & ~TG_LINK) != 0;          // the receiver / FC is sending data
    else if (g_prefs->log_mode == 2) want = m.have_fast && ((m.fast.ls_state >> g_prefs->log_ls) & 1u);
    if (want) {
        g_logOffSince = 0;
        if (!g_log) log_open(m, now);
        if (g_log && (int32_t)(now - g_logNext) >= 0) { log_row(m, now); g_logNext += (uint32_t)g_prefs->log_period * 100; if ((int32_t)(now - g_logNext) > 1000) g_logNext = now; }
        if (g_log && now - g_logFlush >= 5000) { fflush(g_log); g_logFlush = now; }
    } else if (g_log) {                                            // 5 s of patience: a short dropout should not split it into two files
        if (!g_logOffSince) g_logOffSince = now ? now : 1;
        else if (now - g_logOffSince >= 5000) log_close();
    }
}

const LastPos& gpslog_last() { return g_last; }
bool        gpslog_logging() { return g_log != nullptr; }
const char* gpslog_file() { return g_logName; }
uint32_t    gpslog_lines() { return g_lines; }
void        gpslog_flush() { log_close(); if (g_dirty) save_last(); }

const char* gps_map_url(int32_t lat, int32_t lon, char* b, size_t n) {
    char la[24], lo[24];
    auto f = [](int32_t v, char* o, size_t k) { long a = v < 0 ? -(long)v : v; snprintf(o, k, "%s%ld.%07ld", v < 0 ? "-" : "", a / 10000000L, a % 10000000L); };
    f(lat, la, sizeof la); f(lon, lo, sizeof lo);
    snprintf(b, n, "https://maps.google.com/?q=%s,%s", la, lo);
    return b;
}
const char* gps_coord_text(int32_t v, bool lat, char* b, size_t n) {
    long a = v < 0 ? -(long)v : v;
    snprintf(b, n, "%ld.%05ld\xC2\xB0 %c", a / 10000000L, (a % 10000000L) / 100, lat ? (v < 0 ? 'S' : 'N') : (v < 0 ? 'W' : 'E'));
    return b;
}
const char* gps_age_text(const LastPos& p, uint32_t now, char* b, size_t n) {
    if (!p.valid) snprintf(b, n, "No position yet");
    else if (p.live) snprintf(b, n, "Live");
    else if (p.from_file) snprintf(b, n, "Before the last restart");
    else { uint32_t s = (now - p.seen_ms) / 1000;
           if (s < 60) snprintf(b, n, "%lu s ago", (unsigned long)s);
           else if (s < 3600) snprintf(b, n, "%lu min ago", (unsigned long)(s / 60));
           else snprintf(b, n, "%lu h %lu min ago", (unsigned long)(s / 3600), (unsigned long)(s % 3600 / 60)); }
    return b;
}

} // namespace ui

#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  The panel's own settings (PanelPrefs: brightness, dimming, theme, battery, menu effect) for the web editor's
//  backup / restore. The Wi-Fi bridge (net/tunnel_bridge.h) does not forward lines starting with "U" to the
//  engine but hands them over here (the panel answers):
//      UGET            u.bright=80 / u.dim=15,2 / u.theme=1 / u.bat=1,3500,3300,1000 / u.batsnd=low,crit / u.fx=0, then OK
//      USET k=v        one value; ERR if the key or the value is wrong. The theme takes effect after a restart ("OK restart").
//  Arduino-independent, tested on the host.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "panel_prefs.h"

struct PanelCmdResult { bool handled = false, changed = false, theme = false, fx = false; };

namespace panel_cmd_detail {
inline int nums(const char* s, long* a, int max) {
    int n = 0; const char* p = s;
    while (*p && n < max) { char* e; long v = strtol(p, &e, 10); if (e == p) return -1; a[n++] = v; p = e; if (*p == ',') p++; else if (*p) return -1; }
    return n;
}
inline size_t put(char* out, size_t cap, size_t at, const char* fmt, long a = 0, long b = 0, long c = 0, long d = 0) {
    if (at >= cap) return at;
    int k = snprintf(out + at, cap - at, fmt, a, b, c, d);
    return k < 0 ? at : (at + (size_t)k < cap ? at + (size_t)k : cap - 1);
}
}

// line: one line (without the '\n'). Writes the answer into out (with line ends). If it is not a panel command: handled = false.
inline PanelCmdResult panel_prefs_cmd(PanelPrefs& p, const char* line, char* out, size_t cap, size_t* out_len) {
    using namespace panel_cmd_detail;
    PanelCmdResult r; size_t n = 0; if (cap) out[0] = 0;
    if (!strcmp(line, "UGET")) {
        r.handled = true;
        n = put(out, cap, n, "u.bright=%ld\n", p.brightness);
        n = put(out, cap, n, "u.dim=%ld,%ld\n", p.dim_brightness, p.dim_minutes);
        n = put(out, cap, n, "u.theme=%ld\n", p.theme);
        n = put(out, cap, n, "u.bat=%ld,%ld,%ld,%ld\n", p.bat_cells, p.bat_warn_mv, p.bat_crit_mv, p.bat_cal);
        n = put(out, cap, n, "u.batsnd=%ld,%ld\n", p.bat_snd_low, p.bat_snd_crit);
        n = put(out, cap, n, "u.fx=%ld\n", p.menu_fx);
        n = put(out, cap, n, "u.beep=%ld,%ld,%ld,%ld\n", p.beep_on, p.beep_level, p.beep_trim, p.beep_countdown);
        n = put(out, cap, n, "u.beepfb=%ld\n", p.beep_fallback);
        n = put(out, cap, n, "u.log=%ld,%ld,%ld\n", p.log_mode, p.log_ls, p.log_period);
        n = put(out, cap, n, "OK\n");
    } else if (!strncmp(line, "USET ", 5)) {
        r.handled = true;
        const char* kv = line + 5; const char* eq = strchr(kv, '=');
        long a[4]; int c = eq ? nums(eq + 1, a, 4) : -1;
        char key[16] = {}; if (eq && (size_t)(eq - kv) < sizeof key) memcpy(key, kv, (size_t)(eq - kv));
        PanelPrefs q = p; bool ok = c > 0;
        if (!ok) {}
        else if (!strcmp(key, "u.bright") && c == 1) q.brightness = (uint8_t)(a[0] < 0 ? 0 : a[0] > 255 ? 255 : a[0]);
        else if (!strcmp(key, "u.dim") && c == 2) { q.dim_brightness = (uint8_t)(a[0] < 0 ? 0 : a[0] > 255 ? 255 : a[0]); q.dim_minutes = (uint8_t)(a[1] < 0 ? 0 : a[1] > 255 ? 255 : a[1]); }
        else if (!strcmp(key, "u.theme") && c == 1 && a[0] >= 0 && a[0] <= 2) q.theme = (uint8_t)a[0];
        else if (!strcmp(key, "u.bat") && c == 4) { q.bat_cells = (uint8_t)(a[0] < 0 ? 0 : a[0] > 255 ? 255 : a[0]); q.bat_warn_mv = (uint16_t)(a[1] < 0 ? 0 : a[1] > 65535 ? 65535 : a[1]);
                                                     q.bat_crit_mv = (uint16_t)(a[2] < 0 ? 0 : a[2] > 65535 ? 65535 : a[2]); q.bat_cal = (uint16_t)(a[3] < 0 ? 0 : a[3] > 65535 ? 65535 : a[3]); }
        else if (!strcmp(key, "u.batsnd") && c == 2 && a[0] >= 0 && a[0] <= 65535 && a[1] >= 0 && a[1] <= 65535) { q.bat_snd_low = (uint16_t)a[0]; q.bat_snd_crit = (uint16_t)a[1]; }
        else if (!strcmp(key, "u.fx") && c == 1 && (a[0] == 0 || a[0] == 1)) q.menu_fx = (uint8_t)a[0];
        else if (!strcmp(key, "u.beep") && c == 4 && a[0] >= 0 && a[0] <= 1 && a[1] >= 0 && a[1] <= 100 && a[2] >= 0 && a[2] <= 1 && a[3] >= 0 && a[3] <= 30) {
            q.beep_on = (uint8_t)a[0]; q.beep_level = (uint8_t)a[1]; q.beep_trim = (uint8_t)a[2]; q.beep_countdown = (uint8_t)a[3]; }
        else if (!strcmp(key, "u.beepfb") && c == 1 && (a[0] == 0 || a[0] == 1)) q.beep_fallback = (uint8_t)a[0];
        else if (!strcmp(key, "u.log") && c == 3 && a[0] >= 0 && a[0] <= 2 && a[1] >= 0 && a[1] <= 15 && (a[2] == 2 || a[2] == 5 || a[2] == 10 || a[2] == 20 || a[2] == 50)) {
            q.log_mode = (uint8_t)a[0]; q.log_ls = (uint8_t)a[1]; q.log_period = (uint8_t)a[2]; }
        else ok = false;
        if (!ok) n = put(out, cap, n, "ERR bad key or value\n");
        else {
            prefs_sanitize(q);
            r.changed = !prefs_equal(q, p); r.theme = q.theme != p.theme; r.fx = q.menu_fx != p.menu_fx;
            p = q;
            n = put(out, cap, n, r.theme ? "OK restart\n" : "OK\n");
        }
    }
    if (out_len) *out_len = n;
    return r;
}

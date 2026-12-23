#pragma once
// Layout of the home screen (pages and widgets) and the settings of the virtual buttons / axes.
// The panel's own setting (not per model): lives in the file home.bin on the storage (SD / internal flash).
#include <atomic>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#include "telem.h"
#include "../ui/form.h"

#define HOME_MAX_PAGES    6
#define HOME_MAX_WIDGETS  8
#define HOME_VIRT_MAX     16          // virtual buttons (Virt 1-16)
#define HOME_VIRT_NAME    10          // the name is at most 9 characters + a terminating 0
#define HOME_VAX_MAX      8           // virtual axes (VAxis 1-8)
#define HOME_IMG_MAX      8           // picture slots of the picture widgets (the widget's wstart: 1..8)
#define HOME_IMG_NAME     48          // file name of the picture in the images folder, at most 47 characters

// Kind of the virtual axis (its widget follows this)
enum VaxKind : uint8_t { VAX_SLIDER = 0, VAX_SPRING, VAX_SW6, VAX_KIND_COUNT };
inline const char* vax_kind_name(uint8_t k) { static const char* const N[] = { "Slider", "Spring slider", "6-pos switch" }; return k < VAX_KIND_COUNT ? N[k] : "?"; }
// Positions of the 6-position switch (%): the -100..100 range in six equal steps
inline int vax_sw6_value(int pos) { return -100 + pos * 40; }
inline int vax_sw6_pos(int v) { int p = (v + 100 + 20) / 40; return p < 0 ? 0 : (p > 5 ? 5 : p); }

enum HomeWidget : uint8_t {
    HW_NONE = 0,
    HW_GIMBALS,      // the two sticks (Mode 2) with the trims and the AETR values
    HW_TRIMS,        // only the trims: CH1-4 and every channel that has a trim button
    HW_TIMER,        // one timer in large (arc, selectable)
    HW_TIMERS,       // all enabled timers in small
    HW_LINK,         // complete link statistics (3 × 3 tiles)
    HW_LINK_BAR,     // compact link row: LQ, RSSI, SNR, TX power
    HW_CH1_8,        // channel bars
    HW_CH5_12,
    HW_CH9_16,
    HW_CH_ALL,
    HW_VIRT,         // only in older files (1 unit, 2 above 4 buttons): home_sanitize() turns it into HW_VIRT_1U / HW_VIRT_2U
    HW_MODEL,        // active model / profile, input
    HW_VIRT_BIG,     // only in older files (2 units per row of 2 buttons): home_sanitize() turns it into HW_VIRT_2U / HW_VIRT_4U
    HW_VAX1,         // HW_VAX1 + i: the own widget of VAxis i+1 (slider or 6-position switch, according to its kind)
    HW_VAX8 = HW_VAX1 + HOME_VAX_MAX - 1,
    HW_TIMER_SLIM,   // timer in one thin row (name, time, state)
    HW_TIMER_HUGE,   // timer with very large digits (readable from a distance)
    HW_IMAGE,        // a chosen picture from the SD images folder (the size of a big button), with the preset's name next to it (ui/model_image.h)
    HW_TELEM,        // 1-3 telemetry sensors in a row (wstart = 1st TS_* sensor, tsens = 2nd and 3rd; 0: none; shared/telem.h)
    HW_GPS,          // the model's last GPS position with a QR code (ui/gpslog.h), 2 units
    HW_STICK,        // one stick with its trims and the bars of 4 chosen channels (wcfg), 2 units
    HW_CLASSIC,      // the old S3 home screen: two sticks with trims, a timer ring and link chips between them, CH5-8 at the bottom; 5 units
    HW_VIRT_2U,      // virtual buttons (2/4/6/8, the widget's own setting), always 2 units high (home_virt_grid())
    HW_VIRT_3U,      // the same, always 3 units high
    HW_VIRT_1U,      // the same, always 1 unit high: one row
    HW_VIRT_4U,      // the same, always 4 units high
    HW_COUNT
};
#define HOME_CLASSIC_UNITS 5
inline bool home_virt_old(uint8_t t) { return t == HW_VIRT || t == HW_VIRT_BIG; }
inline bool home_is_virt(uint8_t t) { return home_virt_old(t) || (t >= HW_VIRT_2U && t <= HW_VIRT_4U); }

inline const char* home_widget_name(uint8_t w) {
    static const char* const N[HW_COUNT] = { "Empty", "Gimbals", "Trims only", "Timer", "All timers", "Link stats",
                                             "Link summary", "Channels 1-8", "Channels 5-12", "Channels 9-16", "All channels",
                                             "Virtual buttons", "Model info", "Big virtual buttons",
                                             "Virtual axis 1", "Virtual axis 2", "Virtual axis 3", "Virtual axis 4",
                                             "Virtual axis 5", "Virtual axis 6", "Virtual axis 7", "Virtual axis 8",
                                             "Timer (compact)", "Timer (large)", "Model image", "Telemetry", "Model position", "Stick + channels", "Classic S3 home",
                                             "Virtual buttons 2 u (2-8)", "Virtual buttons 3 u (2-8)",
                                             "Virtual buttons 1 u (2-8)", "Virtual buttons 4 u (2-8)" };
    return w < HW_COUNT ? N[w] : "?";
}

// ─── v3 (current) ───────────────────────────────────────────────────────────
// The button widgets get their own count (wcount), and by default continue the numbering where the previous
// button widget left off (in page order, top to bottom). wstart > 0: the widget starts from Virt wstart
// (e.g. the same set on another page), and the numbering continues from there.
struct HomeLayout {
    uint8_t  magic   = 0xA7;
    uint8_t  version = 3;
    uint8_t  pages   = 1;
    uint8_t  w[HOME_MAX_PAGES][HOME_MAX_WIDGETS]      = { { HOME_DEFAULT_PAGE } };   // given by the board profile: exactly one page
    uint8_t  wcount[HOME_MAX_PAGES][HOME_MAX_WIDGETS] = {};   // button widget: 2 / 4 / 6 / 8
    uint8_t  wstart[HOME_MAX_PAGES][HOME_MAX_WIDGETS] = {};   // button widget: 0 = continue, 1..16 = from this Virt
    uint16_t virt_toggle = 0;                                  // bit i: Virt i+1 latches on the screen
    char     virt_name[HOME_VIRT_MAX][HOME_VIRT_NAME] = {};
    uint8_t  vax_kind[HOME_VAX_MAX]  = {};                     // VaxKind
    int8_t   vax_value[HOME_VAX_MAX] = {};                     // last position, %: stays there after a restart too, like a potentiometer
    char     vax_name[HOME_VAX_MAX][HOME_VIRT_NAME] = {};
    // Chosen pictures of the picture widgets (HW_IMAGE): the widget's wstart is the slot number (1..8, 0: no picture).
    // At the end of the structure: older (shorter) v3 files can be loaded too, everything here is empty then.
    char     img_name[HOME_IMG_MAX][HOME_IMG_NAME] = {};
    // 2nd and 3rd sensors of the telemetry widget (HW_TELEM) (the 1st is wstart); 0 = none. At the end: 0 in older files.
    uint8_t  tsens[HOME_MAX_PAGES][HOME_MAX_WIDGETS][2] = {};
    // Settings of the stick widgets (HW_GIMBALS, HW_STICK), 8 slots (home_cfg_*). At the end: 0 = default in older files.
    uint8_t  wcfg[HOME_MAX_PAGES][HOME_MAX_WIDGETS][8] = {};
};
#define HOME_DEF_VIRT_COUNT 4
#define HOME_V3_BASE offsetof(HomeLayout, img_name)   // size of the v3 file without picture slots

// Is it a valid picture file name: not empty, only visible ASCII, contains no path (/, \) and is not ".." etc.
inline bool home_image_name_ok(const char* n) {
    if (!n || !n[0] || n[0] == '.') return false;
    for (const char* c = n; *c; c++) if ((uint8_t)*c < 32 || (uint8_t)*c > 126 || *c == '/' || *c == '\\' || *c == ':') return false;
    return true;
}

// ─── the old files (v1: pages + 8 buttons, v2: + axes) ─────────────────────
struct HomeLayoutV2 {
    uint8_t magic, version, pages;
    uint8_t w[HOME_MAX_PAGES][HOME_MAX_WIDGETS];
    uint8_t virt_count, virt_toggle;
    char    virt_name[8][HOME_VIRT_NAME];
    uint8_t vax_kind[HOME_VAX_MAX]; int8_t vax_value[HOME_VAX_MAX]; char vax_name[HOME_VAX_MAX][HOME_VIRT_NAME];
};
#define HOME_V1_SIZE offsetof(HomeLayoutV2, vax_kind)

// ─── Settings of the stick widgets (wcfg) ──────────────────────────────────────
// Channel slot: 0 = default, 1..16 = CH1..CH16, + HCFG_INV: the position shown is reversed. Trim slot: 0 = default, 1..8 = T1..T8, 9 = none.
//   HW_GIMBALS, HW_CLASSIC: 0 left X, 1 left Y, 2 right X, 3 right Y (default CH4, CH3, CH1, CH2 - Mode 2); 4..7 their trims (default T4, T3, T1, T2)
//   HW_STICK:   0 X, 1 Y (default CH1, CH2); 2, 3 their trims (default T1, T2); 4..7 the channels of the bars (default CH5..CH8)
#define HCFG_INV       0x80
#define HCFG_TRIM_NONE 9
inline bool home_two_sticks(uint8_t t) { return t == HW_GIMBALS || t == HW_CLASSIC; }     // two sticks, with the same settings
inline bool home_has_cfg(uint8_t t) { return home_two_sticks(t) || t == HW_STICK; }
inline bool home_cfg_is_trim(uint8_t t, int k) { return home_two_sticks(t) ? k >= 4 : (k == 2 || k == 3); }
inline int  home_cfg_default(uint8_t t, int k) {
    static const uint8_t G[8] = { 3, 2, 0, 1, 3, 2, 0, 1 }, S[8] = { 0, 1, 0, 1, 4, 5, 6, 7 };
    return home_two_sticks(t) ? G[k & 7] : S[k & 7];
}
inline bool home_cfg_byte_ok(uint8_t t, int k, uint8_t b) {
    if (home_cfg_is_trim(t, k)) return b <= HCFG_TRIM_NONE;
    return (b & 0x7F) <= 16;
}
inline int home_cfg_ch(const HomeLayout& l, int p, int i, int k, bool* inv) {      // the channel (0..15); inv: reversed
    uint8_t b = l.wcfg[p][i][k]; int c = b & 0x7F;
    if (inv) *inv = (b & HCFG_INV) != 0;
    return c >= 1 && c <= 16 ? c - 1 : home_cfg_default(l.w[p][i], k);
}
inline int home_cfg_trim(const HomeLayout& l, int p, int i, int k) {               // the trim (0..7), -1: none
    uint8_t b = l.wcfg[p][i][k];
    if (b == HCFG_TRIM_NONE) return -1;
    return b >= 1 && b <= 8 ? b - 1 : home_cfg_default(l.w[p][i], k);
}
inline int home_page_widgets(const HomeLayout& l, int p) {
    int n = 0; while (n < HOME_MAX_WIDGETS && l.w[p][n] != HW_NONE) n++; return n;
}

// After loading / while editing: repairing invalid values; compacting the widget lists (no holes).
inline void home_sanitize(HomeLayout& l) {
    if (l.magic != 0xA7 || l.version != 3) { l = HomeLayout{}; return; }
    for (int i = 0; i < HOME_VAX_MAX; i++) {
        if (l.vax_kind[i] >= VAX_KIND_COUNT) l.vax_kind[i] = VAX_SLIDER;
        if (l.vax_value[i] < -100) l.vax_value[i] = -100;
        if (l.vax_value[i] > 100) l.vax_value[i] = 100;
        if (l.vax_kind[i] == VAX_SPRING) l.vax_value[i] = 0;
        if (l.vax_kind[i] == VAX_SW6) l.vax_value[i] = (int8_t)vax_sw6_value(vax_sw6_pos(l.vax_value[i]));
        l.vax_name[i][HOME_VIRT_NAME - 1] = 0;
        for (char* c = l.vax_name[i]; *c; c++) if ((uint8_t)*c < 32 || (uint8_t)*c > 126) *c = '?';
    }
    if (l.pages < 1) l.pages = 1;
    if (l.pages > HOME_MAX_PAGES) l.pages = HOME_MAX_PAGES;
    for (int p = 0; p < HOME_MAX_PAGES; p++) {
        uint8_t t[HOME_MAX_WIDGETS] = {}, c[HOME_MAX_WIDGETS] = {}, s[HOME_MAX_WIDGETS] = {}, x[HOME_MAX_WIDGETS][2] = {}, g[HOME_MAX_WIDGETS][8] = {}; int n = 0;
        if (p < l.pages) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (l.w[p][i] > HW_NONE && l.w[p][i] < HW_COUNT) {
            t[n] = l.w[p][i];
            if (home_is_virt(t[n])) {
                c[n] = l.wcount[p][i]; if (c[n] != 2 && c[n] != 4 && c[n] != 6 && c[n] != 8) c[n] = HOME_DEF_VIRT_COUNT;
                if (t[n] == HW_VIRT) t[n] = c[n] <= 4 ? HW_VIRT_1U : HW_VIRT_2U;                // older file: the widget that looks the same
                else if (t[n] == HW_VIRT_BIG) t[n] = c[n] == 2 ? HW_VIRT_2U : HW_VIRT_4U;       // (6 / 8 big ones took 6 / 8 units, now 4)
                s[n] = l.wstart[p][i] <= HOME_VIRT_MAX ? l.wstart[p][i] : 0;
            } else if (t[n] == HW_IMAGE) {
                s[n] = l.wstart[p][i] <= HOME_IMG_MAX ? l.wstart[p][i] : 0;
            } else if (t[n] == HW_TELEM) {
                s[n] = l.wstart[p][i] < TS_COUNT ? l.wstart[p][i] : 0;
                for (int k = 0; k < 2; k++) x[n][k] = l.tsens[p][i][k] < TS_COUNT ? l.tsens[p][i][k] : 0;
            } else if (home_has_cfg(t[n])) {
                for (int k = 0; k < 8; k++) g[n][k] = home_cfg_byte_ok(t[n], k, l.wcfg[p][i][k]) ? l.wcfg[p][i][k] : 0;
            }
            n++;
        }
        memcpy(l.w[p], t, sizeof t); memcpy(l.wcount[p], c, sizeof c); memcpy(l.wstart[p], s, sizeof s); memcpy(l.tsens[p], x, sizeof x); memcpy(l.wcfg[p], g, sizeof g);
    }
    for (int i = 0; i < HOME_VIRT_MAX; i++) {
        l.virt_name[i][HOME_VIRT_NAME - 1] = 0;
        for (char* c = l.virt_name[i]; *c; c++) if ((uint8_t)*c < 32 || (uint8_t)*c > 126) *c = '?';
    }
    // picture slots: bad names and slots no longer used by any widget are deleted
    uint8_t usedImg = 0;
    for (int p = 0; p < l.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++)
        if (l.w[p][i] == HW_IMAGE && l.wstart[p][i]) usedImg |= (uint8_t)(1u << (l.wstart[p][i] - 1));
    for (int k = 0; k < HOME_IMG_MAX; k++) {
        l.img_name[k][HOME_IMG_NAME - 1] = 0;
        if (!(usedImg & (1u << k)) || !home_image_name_ok(l.img_name[k])) memset(l.img_name[k], 0, HOME_IMG_NAME);
    }
}

// The chosen picture of a picture widget ("" if none).
inline const char* home_image_of(const HomeLayout& l, int p, int i) {
    if (p < 0 || p >= HOME_MAX_PAGES || i < 0 || i >= HOME_MAX_WIDGETS || l.w[p][i] != HW_IMAGE) return "";
    int s = l.wstart[p][i]; return (s >= 1 && s <= HOME_IMG_MAX) ? l.img_name[s - 1] : "";
}
// Choosing a picture for a picture widget (name == "" or nullptr: no picture). The widget gets its own slot: the existing one
// if only it uses that, otherwise the first free one. false: all 8 slots are taken.
inline bool home_image_set(HomeLayout& l, int p, int i, const char* name) {
    if (p < 0 || p >= HOME_MAX_PAGES || i < 0 || i >= HOME_MAX_WIDGETS || l.w[p][i] != HW_IMAGE) return false;
    if (!name || !name[0]) { l.wstart[p][i] = 0; return true; }
    if (!home_image_name_ok(name) || strlen(name) >= HOME_IMG_NAME) return false;
    int users[HOME_IMG_MAX + 1] = {};
    for (int pp = 0; pp < l.pages; pp++) for (int k = 0; k < HOME_MAX_WIDGETS; k++)
        if (l.w[pp][k] == HW_IMAGE && l.wstart[pp][k] <= HOME_IMG_MAX) users[l.wstart[pp][k]]++;
    int s = l.wstart[p][i];
    if (s < 1 || s > HOME_IMG_MAX || users[s] != 1) {
        s = 0; for (int k = 1; k <= HOME_IMG_MAX && !s; k++) if (!users[k]) s = k;
        if (!s) return false;
    }
    l.wstart[p][i] = (uint8_t)s; snprintf(l.img_name[s - 1], HOME_IMG_NAME, "%s", name);
    return true;
}

// The current layout from the contents of the file (any version). In old files every button widget showed the buttons from Virt 1
// to the old common count: this is kept (wstart = 1).
// Counter of layout files modified from outside (companion: restoring a backup); the panel reloads based on this.
inline std::atomic<uint32_t>& home_file_rev() { static std::atomic<uint32_t> r{0}; return r; }

inline bool home_from_bytes(const uint8_t* b, size_t n, HomeLayout& out) {
    if (n < 2 || b[0] != 0xA7) return false;
    if (b[1] == 3) {                         // a v3 file without the picture slots (older, shorter) is fine too: they are empty there
        if (n < HOME_V3_BASE) return false;
        HomeLayout l; memcpy(&l, b, n < sizeof l ? n : sizeof l); home_sanitize(l); out = l; return true;
    }
    if (b[1] != 1 && b[1] != 2) return false;
    if (n < HOME_V1_SIZE) return false;
    HomeLayoutV2 o; memset(&o, 0, sizeof o); memcpy(&o, b, n < sizeof o ? n : sizeof o);
    HomeLayout l; l.pages = o.pages; memcpy(l.w, o.w, sizeof l.w);
    int cnt = (o.virt_count == 2 || o.virt_count == 4 || o.virt_count == 6 || o.virt_count == 8) ? o.virt_count : HOME_DEF_VIRT_COUNT;
    for (int p = 0; p < HOME_MAX_PAGES; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++)
        if (home_is_virt(l.w[p][i])) { l.wcount[p][i] = (uint8_t)cnt; l.wstart[p][i] = 1; }
    l.virt_toggle = o.virt_toggle;
    memcpy(l.virt_name, o.virt_name, sizeof o.virt_name);
    if (b[1] == 2 && n >= sizeof o) { memcpy(l.vax_kind, o.vax_kind, sizeof l.vax_kind); memcpy(l.vax_value, o.vax_value, sizeof l.vax_value); memcpy(l.vax_name, o.vax_name, sizeof l.vax_name); }
    home_sanitize(l); out = l; return true;
}

// First button (0-based) and count of a button widget; the numbering continues in the order of pages / widgets.
// Buttons beyond 16 are left out (count becomes smaller).
inline bool home_virt_range(const HomeLayout& l, int page, int idx, int* first, int* count) {
    int next = 0;
    for (int p = 0; p < l.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) {
        if (!home_is_virt(l.w[p][i])) continue;
        int f = l.wstart[p][i] ? l.wstart[p][i] - 1 : next, c = l.wcount[p][i];
        if (f + c > HOME_VIRT_MAX) c = HOME_VIRT_MAX - f;
        if (c < 0) c = 0;
        if (p == page && i == idx) { *first = f; *count = c; return true; }
        next = f + c;
    }
    *first = 0; *count = 0; return false;
}
// ─── Standard widget size ─────────────────────────────────────────────────
// One column of the home screen is HOME_PAGE_UNITS units high: this many 1-unit widgets fill it without scrolling.
// Every widget is a whole number of units high (1, 2, ...); k units = k * HOME_UNIT_PX + (k - 1) * HOME_GAP_PX pixels.
// More units on a page: the page stays scrollable.
// The number and size of the units come from the board profile (ui/form.h): the file format and the layout are the same on both boards.
constexpr int home_units_px(int k) { return k <= 0 ? 0 : k * HOME_UNIT_PX + (k - 1) * HOME_GAP_PX; }
// Grid of a virtual button widget. Its height is fixed (1-4 units), whatever the number of buttons: one row in 1 unit and up to
// 2 buttons, otherwise two rows (4 = 2x2, 6 = 3x2, 8 = 4x2, columns x rows).
inline int home_virt_units(uint8_t t) { return t == HW_VIRT_4U || t == HW_VIRT_BIG ? 4 : t == HW_VIRT_3U ? 3 : t == HW_VIRT_2U ? 2 : 1; }
inline void home_virt_grid(int units, int n, int* cols, int* rows) {
    if (n < 1) n = 1;
    *rows = units == 1 || n <= 2 ? 1 : 2; *cols = (n + *rows - 1) / *rows;
}
// Name of a placed widget: the button widgets show their own number of buttons.
inline const char* home_widget_title(const HomeLayout& l, int p, int i, char* b, int n) {
    uint8_t t = l.w[p][i];
    if (home_is_virt(t)) snprintf(b, n, "Virtual buttons (%d)", l.wcount[p][i]);
    else snprintf(b, n, "%s", home_widget_name(t));
    return b;
}
// Height of a widget in units. trims: number of rows in the "Trims only" widget (depends on the model, matters only there).
inline int home_widget_units(const HomeLayout& l, int p, int i, int trimCount) {
    if (p < 0 || p >= HOME_MAX_PAGES || i < 0 || i >= HOME_MAX_WIDGETS) return 0;
    uint8_t t = l.w[p][i];
    if (home_is_virt(t)) { int f, c; home_virt_range(l, p, i, &f, &c); return c <= 0 ? 1 : home_virt_units(t); }   // none of the 16 buttons left: a 1-unit message
    switch (t) {
        case HW_NONE: return 0;
        case HW_GIMBALS: case HW_STICK: case HW_TIMER: case HW_TIMER_HUGE: case HW_LINK: case HW_CH_ALL: case HW_IMAGE: case HW_GPS: return 2;
        case HW_CLASSIC: return HOME_CLASSIC_UNITS;
        case HW_TRIMS: return trimCount <= 4 ? 1 : 2;
        default: return t < HW_COUNT ? 1 : 0;              // times, link row, channels (8), model, axes, telemetry
    }
}
inline int home_page_units(const HomeLayout& l, int p, int trimCount) {
    int u = 0; for (int i = 0; i < HOME_MAX_WIDGETS; i++) u += home_widget_units(l, p, i, trimCount); return u;
}

// The chosen sensors of the telemetry widget in order (the 0s are left out); the count is 0..3.
inline int home_telem_sensors(const HomeLayout& l, int p, int i, uint8_t out[3]) {
    if (p < 0 || p >= HOME_MAX_PAGES || i < 0 || i >= HOME_MAX_WIDGETS || l.w[p][i] != HW_TELEM) return 0;
    uint8_t v[3] = { l.wstart[p][i], l.tsens[p][i][0], l.tsens[p][i][1] }; int n = 0;
    for (uint8_t x : v) if (x && x < TS_COUNT) out[n++] = x;
    return n;
}
// Swapping / copying widget data between two places (order, delete in the editor)
inline void home_widget_swap(HomeLayout& l, int p, int i, int j) {
    uint8_t t;
    t = l.w[p][i]; l.w[p][i] = l.w[p][j]; l.w[p][j] = t;
    t = l.wcount[p][i]; l.wcount[p][i] = l.wcount[p][j]; l.wcount[p][j] = t;
    t = l.wstart[p][i]; l.wstart[p][i] = l.wstart[p][j]; l.wstart[p][j] = t;
    for (int k = 0; k < 2; k++) { t = l.tsens[p][i][k]; l.tsens[p][i][k] = l.tsens[p][j][k]; l.tsens[p][j][k] = t; }
    for (int k = 0; k < 8; k++) { t = l.wcfg[p][i][k]; l.wcfg[p][i][k] = l.wcfg[p][j][k]; l.wcfg[p][j][k] = t; }
}
inline void home_widget_remove(HomeLayout& l, int p, int idx) {
    for (int k = idx; k < HOME_MAX_WIDGETS - 1; k++) home_widget_swap(l, p, k, k + 1);
    l.w[p][HOME_MAX_WIDGETS - 1] = HW_NONE; l.wcount[p][HOME_MAX_WIDGETS - 1] = 0; l.wstart[p][HOME_MAX_WIDGETS - 1] = 0;
    l.tsens[p][HOME_MAX_WIDGETS - 1][0] = l.tsens[p][HOME_MAX_WIDGETS - 1][1] = 0;
    memset(l.wcfg[p][HOME_MAX_WIDGETS - 1], 0, 8);
}

// The Virts used by the placed button widgets (bit mask).
inline uint16_t home_virt_used(const HomeLayout& l) {
    uint16_t m = 0;
    for (int p = 0; p < l.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (home_is_virt(l.w[p][i])) {
        int f, c; home_virt_range(l, p, i, &f, &c);
        for (int k = 0; k < c; k++) m |= (uint16_t)(1u << (f + k));
    }
    return m;
}

// Displayed name of Virt i+1 (if it has no name of its own: "Virt N").
inline const char* home_virt_label(const HomeLayout* l, int i, char* b, int n) {
    if (l && i >= 0 && i < HOME_VIRT_MAX && l->virt_name[i][0]) { strncpy(b, l->virt_name[i], n - 1); b[n - 1] = 0; }
    else snprintf(b, n, "Virt %d", i + 1);
    return b;
}

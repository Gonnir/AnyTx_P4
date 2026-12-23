#pragma once
// A kezdőképernyő elrendezése (oldalak és widgetek) és a virtuális gombok / tengelyek beállítása.
// A panel saját beállítása (nem modellenként): a tárolón (SD / belső flash) a home.bin fájlban él.
#include <atomic>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#include "telem.h"
#include "../ui/form.h"

#define HOME_MAX_PAGES    6
#define HOME_MAX_WIDGETS  8
#define HOME_VIRT_MAX     16          // virtuális gombok (Virt 1-16)
#define HOME_VIRT_NAME    10          // a név legfeljebb 9 karakter + lezáró 0
#define HOME_VAX_MAX      8           // virtuális tengelyek (VAxis 1-8)
#define HOME_IMG_MAX      8           // képes widgetek képhelyei (a widget wstart-ja: 1..8)
#define HOME_IMG_NAME     48          // a kép fájlneve az images mappában, legfeljebb 47 karakter

// A virtuális tengely fajtája (a widgetje ehhez igazodik)
enum VaxKind : uint8_t { VAX_SLIDER = 0, VAX_SPRING, VAX_SW6, VAX_KIND_COUNT };
inline const char* vax_kind_name(uint8_t k) { static const char* const N[] = { "Slider", "Spring slider", "6-pos switch" }; return k < VAX_KIND_COUNT ? N[k] : "?"; }
// A 6 állású kapcsoló állásai (%): a -100..100 tartomány hat egyenlő lépésben
inline int vax_sw6_value(int pos) { return -100 + pos * 40; }
inline int vax_sw6_pos(int v) { int p = (v + 100 + 20) / 40; return p < 0 ? 0 : (p > 5 ? 5 : p); }

enum HomeWidget : uint8_t {
    HW_NONE = 0,
    HW_GIMBALS,      // a két bot (Mode 2) a trimekkel és az AETR-értékekkel
    HW_TRIMS,        // csak a trimek: CH1-4 és minden csatorna, amelyhez trim-gomb tartozik
    HW_TIMER,        // egy időzítő nagyban (ív, választható)
    HW_TIMERS,       // az összes engedélyezett időzítő kicsiben
    HW_LINK,         // teljes link-statisztika (3 × 3 csempe)
    HW_LINK_BAR,     // tömör link-sor: LQ, RSSI, SNR, TX teljesítmény
    HW_CH1_8,        // csatorna-sávok
    HW_CH5_12,
    HW_CH9_16,
    HW_CH_ALL,
    HW_VIRT,         // virtuális gombok (2/4/6/8 db, a widget saját beállítása)
    HW_MODEL,        // aktív modell / profil, bemenet
    HW_VIRT_BIG,     // virtuális gombok nagyban: 2 oszlop, kétszeres magasság, nagy felirat
    HW_VAX1,         // HW_VAX1 + i: a VAxis i+1 saját widgetje (csúszka vagy 6 állású kapcsoló, a fajtája szerint)
    HW_VAX8 = HW_VAX1 + HOME_VAX_MAX - 1,
    HW_TIMER_SLIM,   // időzítő egy vékony sorban (név, idő, állapot)
    HW_TIMER_HUGE,   // időzítő nagyon nagy számokkal (messziről is olvasható)
    HW_IMAGE,        // választott kép az SD images mappájából (egy nagy gomb méretében), mellette a preset neve (ui/model_image.h)
    HW_TELEM,        // 1-3 telemetria-szenzor egy sorban (wstart = 1. TS_* szenzor, tsens = 2. és 3.; 0: nincs; shared/telem.h)
    HW_GPS,          // a modell utolsó GPS-pozíciója QR-kóddal (ui/gpslog.h), 2 egység
    HW_STICK,        // egy bot a trimjeivel és 4 választott csatorna sávja (wcfg), 2 egység
    HW_CLASSIC,      // a régi S3-as kezdőképernyő: két bot trimekkel, köztük időzítő-gyűrű és link-chipek, alul CH5-8; 5 egység
    HW_COUNT
};
#define HOME_CLASSIC_UNITS 5
inline bool home_is_virt(uint8_t t) { return t == HW_VIRT || t == HW_VIRT_BIG; }

inline const char* home_widget_name(uint8_t w) {
    static const char* const N[HW_COUNT] = { "Empty", "Gimbals", "Trims only", "Timer", "All timers", "Link stats",
                                             "Link summary", "Channels 1-8", "Channels 5-12", "Channels 9-16", "All channels",
                                             "Virtual buttons", "Model info", "Big virtual buttons",
                                             "Virtual axis 1", "Virtual axis 2", "Virtual axis 3", "Virtual axis 4",
                                             "Virtual axis 5", "Virtual axis 6", "Virtual axis 7", "Virtual axis 8",
                                             "Timer (compact)", "Timer (large)", "Model image", "Telemetry", "Model position", "Stick + channels", "Classic S3 home" };
    return w < HW_COUNT ? N[w] : "?";
}

// ─── v3 (aktuális) ───────────────────────────────────────────────────────────
// A gomb-widgetek saját darabszámot kapnak (wcount), és alapból ott folytatják a számozást, ahol az előző
// gomb-widget abbahagyta (oldalak sorrendjében, fentről lefelé). wstart > 0: a widget a Virt wstart-tól indul
// (pl. ugyanaz a készlet egy másik oldalon is), és innen folytatódik tovább a számozás.
struct HomeLayout {
    uint8_t  magic   = 0xA7;
    uint8_t  version = 3;
    uint8_t  pages   = 1;
    uint8_t  w[HOME_MAX_PAGES][HOME_MAX_WIDGETS]      = { { HOME_DEFAULT_PAGE } };   // a lapprofil adja: pont egy oldal
    uint8_t  wcount[HOME_MAX_PAGES][HOME_MAX_WIDGETS] = {};   // gomb-widget: 2 / 4 / 6 / 8
    uint8_t  wstart[HOME_MAX_PAGES][HOME_MAX_WIDGETS] = {};   // gomb-widget: 0 = folytatás, 1..16 = ettől a Virt-től
    uint16_t virt_toggle = 0;                                  // bit i: a Virt i+1 a képernyőn reteszel
    char     virt_name[HOME_VIRT_MAX][HOME_VIRT_NAME] = {};
    uint8_t  vax_kind[HOME_VAX_MAX]  = {};                     // VaxKind
    int8_t   vax_value[HOME_VAX_MAX] = {};                     // utolsó állás, %: újraindítás után is ott marad, mint egy potméter
    char     vax_name[HOME_VAX_MAX][HOME_VIRT_NAME] = {};
    // A képes widgetek (HW_IMAGE) választott képei: a widget wstart-ja a hely sorszáma (1..8, 0: nincs kép).
    // A struktúra végén van: a régebbi (rövidebb) v3-as fájlok is betölthetők, akkor itt minden üres.
    char     img_name[HOME_IMG_MAX][HOME_IMG_NAME] = {};
    // A telemetria-widget (HW_TELEM) 2. és 3. szenzora (az 1. a wstart); 0 = nincs. A végén: a régebbi fájlokban 0.
    uint8_t  tsens[HOME_MAX_PAGES][HOME_MAX_WIDGETS][2] = {};
    // A botos widgetek (HW_GIMBALS, HW_STICK) beállítása, 8 hely (home_cfg_*). A végén: a régebbi fájlokban 0 = alap.
    uint8_t  wcfg[HOME_MAX_PAGES][HOME_MAX_WIDGETS][8] = {};
};
#define HOME_DEF_VIRT_COUNT 4
#define HOME_V3_BASE offsetof(HomeLayout, img_name)   // a képhelyek nélküli v3-as fájl mérete

// Érvényes képfájlnév-e: nem üres, csak látható ASCII, nincs benne útvonal (/, \) és nem ".." stb.
inline bool home_image_name_ok(const char* n) {
    if (!n || !n[0] || n[0] == '.') return false;
    for (const char* c = n; *c; c++) if ((uint8_t)*c < 32 || (uint8_t)*c > 126 || *c == '/' || *c == '\\' || *c == ':') return false;
    return true;
}

// ─── a régi fájlok (v1: oldalak + 8 gomb, v2: + tengelyek) ─────────────────────
struct HomeLayoutV2 {
    uint8_t magic, version, pages;
    uint8_t w[HOME_MAX_PAGES][HOME_MAX_WIDGETS];
    uint8_t virt_count, virt_toggle;
    char    virt_name[8][HOME_VIRT_NAME];
    uint8_t vax_kind[HOME_VAX_MAX]; int8_t vax_value[HOME_VAX_MAX]; char vax_name[HOME_VAX_MAX][HOME_VIRT_NAME];
};
#define HOME_V1_SIZE offsetof(HomeLayoutV2, vax_kind)

// ─── A botos widgetek beállítása (wcfg) ──────────────────────────────────────
// Csatorna-hely: 0 = alap, 1..16 = CH1..CH16, + HCFG_INV: a mutatott állás fordítva. Trim-hely: 0 = alap, 1..8 = T1..T8, 9 = nincs.
//   HW_GIMBALS, HW_CLASSIC: 0 bal X, 1 bal Y, 2 jobb X, 3 jobb Y (alap CH4, CH3, CH1, CH2 - Mode 2); 4..7 a trimjeik (alap T4, T3, T1, T2)
//   HW_STICK:   0 X, 1 Y (alap CH1, CH2); 2, 3 a trimjeik (alap T1, T2); 4..7 a sávok csatornái (alap CH5..CH8)
#define HCFG_INV       0x80
#define HCFG_TRIM_NONE 9
inline bool home_two_sticks(uint8_t t) { return t == HW_GIMBALS || t == HW_CLASSIC; }     // két bot, ugyanazzal a beállítással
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
inline int home_cfg_ch(const HomeLayout& l, int p, int i, int k, bool* inv) {      // a csatorna (0..15); inv: fordítva
    uint8_t b = l.wcfg[p][i][k]; int c = b & 0x7F;
    if (inv) *inv = (b & HCFG_INV) != 0;
    return c >= 1 && c <= 16 ? c - 1 : home_cfg_default(l.w[p][i], k);
}
inline int home_cfg_trim(const HomeLayout& l, int p, int i, int k) {               // a trim (0..7), -1: nincs
    uint8_t b = l.wcfg[p][i][k];
    if (b == HCFG_TRIM_NONE) return -1;
    return b >= 1 && b <= 8 ? b - 1 : home_cfg_default(l.w[p][i], k);
}
inline int home_page_widgets(const HomeLayout& l, int p) {
    int n = 0; while (n < HOME_MAX_WIDGETS && l.w[p][n] != HW_NONE) n++; return n;
}

// Betöltés után / szerkesztéskor: érvénytelen értékek javítása; a widget-listák tömörítése (nincs lyuk).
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
    // képhelyek: a hibás nevek és a már egyik widget által sem használt helyek törlődnek
    uint8_t usedImg = 0;
    for (int p = 0; p < l.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++)
        if (l.w[p][i] == HW_IMAGE && l.wstart[p][i]) usedImg |= (uint8_t)(1u << (l.wstart[p][i] - 1));
    for (int k = 0; k < HOME_IMG_MAX; k++) {
        l.img_name[k][HOME_IMG_NAME - 1] = 0;
        if (!(usedImg & (1u << k)) || !home_image_name_ok(l.img_name[k])) memset(l.img_name[k], 0, HOME_IMG_NAME);
    }
}

// Egy képes widget választott képe ("" ha nincs).
inline const char* home_image_of(const HomeLayout& l, int p, int i) {
    if (p < 0 || p >= HOME_MAX_PAGES || i < 0 || i >= HOME_MAX_WIDGETS || l.w[p][i] != HW_IMAGE) return "";
    int s = l.wstart[p][i]; return (s >= 1 && s <= HOME_IMG_MAX) ? l.img_name[s - 1] : "";
}
// Kép választása egy képes widgethez (name == "" vagy nullptr: nincs kép). A widget saját helyet kap: a meglévőt,
// ha csak ő használja, különben az első szabadot. false: mind a 8 hely foglalt.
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

// A fájl tartalmából (bármelyik verzió) a mai elrendezés. A régi fájlokban minden gomb-widget a Virt 1-től
// a régi közös darabszámig mutatta a gombokat: ezt tartja meg (wstart = 1).
// Kívülről (companion: mentés visszaállítása) módosított elrendezés-fájlok számlálója; a panel ebből tölti újra.
inline std::atomic<uint32_t>& home_file_rev() { static std::atomic<uint32_t> r{0}; return r; }

inline bool home_from_bytes(const uint8_t* b, size_t n, HomeLayout& out) {
    if (n < 2 || b[0] != 0xA7) return false;
    if (b[1] == 3) {                         // a képhelyek nélküli (régebbi, rövidebb) v3-as fájl is jó: ott üresek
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

// Egy gomb-widget első gombja (0 alapú) és darabszáma; a számozás oldalak / widgetek sorrendjében folytatódik.
// A 16 fölé lógó gombok elmaradnak (count kisebb lesz).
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
// ─── Szabványos widget-méret ─────────────────────────────────────────────────
// A kezdőképernyő egy oszlopa HOME_PAGE_UNITS egységnyi magas: ennyi 1 egységes widget görgetés nélkül kitölti.
// Minden widget egész számú egység magas (1, 2, ...); k egység = k * HOME_UNIT_PX + (k - 1) * HOME_GAP_PX pixel.
// Több egység egy oldalon: az oldal görgethető marad.
// Az egységek száma és mérete a lapprofilból jön (ui/form.h): a fájlformátum és az elrendezés mindkét lapon azonos.
constexpr int home_units_px(int k) { return k <= 0 ? 0 : k * HOME_UNIT_PX + (k - 1) * HOME_GAP_PX; }
// A virtuálisgomb-widget rácsa: oszlopok és sorok (normál: 1-4 oszlop, 1-2 sor; nagy: 2 oszlop, soronként 2 egység).
inline void home_virt_grid(bool big, int n, int* cols, int* rows) {
    int c = big ? (n <= 1 ? 1 : 2) : (n <= 4 ? (n < 1 ? 1 : n) : (n <= 6 ? 3 : 4));
    *cols = c; *rows = n <= 0 ? 1 : (n + c - 1) / c;
}
// Egy widget magassága egységekben. trims: a "Trims only" widget sorainak száma (a modelltől függ, csak ott számít).
inline int home_widget_units(const HomeLayout& l, int p, int i, int trimCount) {
    if (p < 0 || p >= HOME_MAX_PAGES || i < 0 || i >= HOME_MAX_WIDGETS) return 0;
    uint8_t t = l.w[p][i];
    switch (t) {
        case HW_NONE: return 0;
        case HW_GIMBALS: case HW_STICK: case HW_TIMER: case HW_TIMER_HUGE: case HW_LINK: case HW_CH_ALL: case HW_IMAGE: case HW_GPS: return 2;
        case HW_CLASSIC: return HOME_CLASSIC_UNITS;
        case HW_TRIMS: return trimCount <= 4 ? 1 : 2;
        case HW_VIRT: case HW_VIRT_BIG: {
            int f, c; home_virt_range(l, p, i, &f, &c); if (c > 8) c = 8;
            if (c <= 0) return 1;
            int cols, rows; home_virt_grid(t == HW_VIRT_BIG, c, &cols, &rows);
            return t == HW_VIRT_BIG ? rows * 2 : rows;
        }
        default: return t < HW_COUNT ? 1 : 0;              // idők, link-sor, csatornák (8), modell, tengelyek, telemetria
    }
}
inline int home_page_units(const HomeLayout& l, int p, int trimCount) {
    int u = 0; for (int i = 0; i < HOME_MAX_WIDGETS; i++) u += home_widget_units(l, p, i, trimCount); return u;
}

// A telemetria-widget választott szenzorai sorban (a 0-k kimaradnak); a darabszám 0..3.
inline int home_telem_sensors(const HomeLayout& l, int p, int i, uint8_t out[3]) {
    if (p < 0 || p >= HOME_MAX_PAGES || i < 0 || i >= HOME_MAX_WIDGETS || l.w[p][i] != HW_TELEM) return 0;
    uint8_t v[3] = { l.wstart[p][i], l.tsens[p][i][0], l.tsens[p][i][1] }; int n = 0;
    for (uint8_t x : v) if (x && x < TS_COUNT) out[n++] = x;
    return n;
}
// Widget-adatok cseréje / másolása két hely között (sorrend, törlés a szerkesztőben)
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

// A kint lévő gomb-widgetek által használt Virt-ek (bitmaszk).
inline uint16_t home_virt_used(const HomeLayout& l) {
    uint16_t m = 0;
    for (int p = 0; p < l.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (home_is_virt(l.w[p][i])) {
        int f, c; home_virt_range(l, p, i, &f, &c);
        for (int k = 0; k < c; k++) m |= (uint16_t)(1u << (f + k));
    }
    return m;
}

// A Virt i+1 megjelenített neve (ha nincs saját neve: "Virt N").
inline const char* home_virt_label(const HomeLayout* l, int i, char* b, int n) {
    if (l && i >= 0 && i < HOME_VIRT_MAX && l->virt_name[i][0]) { strncpy(b, l->virt_name[i], n - 1); b[n - 1] = 0; }
    else snprintf(b, n, "Virt %d", i + 1);
    return b;
}

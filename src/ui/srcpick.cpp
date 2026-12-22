#include "srcpick.h"
#include "logic.h"
#include "pio.h"
#include "theme.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
Model* g_m = nullptr;
// A forrásfajták sorrendje a listában (az EdgeTX-hez hasonlóan: bemenetek, botok, kapcsolók, a többi)
const uint8_t ORDER[] = { LSO_INPUT, LSO_AXIS, LSO_PAXIS, LSO_VAXIS, LSO_MAX, LSO_TRIM, LSO_GVAR, LSO_CHANNEL, LSO_BUTTON, LSO_PBTN, LSO_VIRT, LSO_LOGIC };

struct SrcState {
    SrcCb cb; void* user;
    int n = 0; uint8_t t[200], i[200]; char lbl[200][28]; const char* opt[200];
};
void src_del(lv_event_t* e) { delete (SrcState*)lv_event_get_user_data(e); }
void src_pick(int k, void* u) { SrcState* s = (SrcState*)u; if (k >= 0 && k < s->n && s->cb) s->cb(s->t[k], s->i[k], s->user); }

// Egy fajta elemei közül azok, amelyeket érdemes kínálni (a betanított vezérlők mindig, a nyers gombok a készülék számáig)
int item_count(uint8_t t) {
    int n = ls_op_count(t);
    if (t == LSO_BUTTON && g_m) {
        int k = g_m->have_fast ? g_m->fast.num_buttons : 0; if (k < 8) k = 8;
        for (const auto& c : g_m->ctl) if (c.type == LSO_BUTTON && c.idx + 1 > k) k = c.idx + 1;
        if (k < n) n = k;
    }
    return n;
}

struct WvState { NumCb cb; void* user; lv_obj_t* num; NumSpec spec; };
const char* GV_OPTS[1 + 2 * GVAR_MAX]; char GV_N[1 + 2 * GVAR_MAX][10];
void wv_del(lv_event_t* e) { delete (WvState*)lv_event_get_user_data(e); }
// A mezőcímek tartósak legyenek (a választó és a tesztregiszter a mutatót tartja): kis, újrahasznosított tár
const char* intern(const char* s) {
    static char pool[24][48]; static int n = 0;
    for (int i = 0; i < n; i++) if (!strcmp(pool[i], s)) return pool[i];
    if (n >= 24) return "Value source";
    snprintf(pool[n], sizeof pool[0], "%s", s); return pool[n++];
}

struct CvState { CurveCb cb; void* user; WireCurveRef cur; };
const char* const CK_N[] = { "None", "Expo", "Diff", "Function", "Curve" };
const char* const FN_N[] = { "x > 0", "x < 0", "|x|", "f > 0", "f < 0", "|f|" };
char g_cvN[2 * CURVE_MAX + 1][20]; const char* g_cvO[2 * CURVE_MAX + 1];
void cv_del(lv_event_t* e) { delete (CvState*)lv_event_get_user_data(e); }
int ck_pos(const WireCurveRef& r) {
    if ((r.type == CURVE_EXPO || r.type == CURVE_DIFF || r.type == CURVE_FUNC) && r.value == 0) return 0;
    return r.type == CURVE_EXPO ? 1 : r.type == CURVE_DIFF ? 2 : r.type == CURVE_FUNC ? 3 : r.type == CURVE_CUSTOM ? 4 : 0;
}
const NumSpec S_CV = { -100, 100, 1, 0, "%", "Curve value" };
} // namespace

void srcpick_init(Model* m) { g_m = m; }

const char* src_name(uint8_t t, uint8_t i, char* b, size_t n) {
    if (t == LSO_NONE) { snprintf(b, n, "None"); return b; }
    return logic_op_label(t, i, b, n);
}

lv_obj_t* src_field_create(lv_obj_t* parent, const char* title, uint32_t kinds, const char* noneLabel, uint8_t t, uint8_t i, SrcCb cb, void* user) {
    SrcState* s = new SrcState(); s->cb = cb; s->user = user;
    int cur = 0;
    auto add = [&](uint8_t tt, uint8_t ii, const char* text) {
        if (s->n >= 200) return;
        s->t[s->n] = tt; s->i[s->n] = ii; snprintf(s->lbl[s->n], sizeof s->lbl[0], "%s", text); s->opt[s->n] = s->lbl[s->n];
        if (tt == t && ii == i) cur = s->n;
        s->n++;
    };
    if (noneLabel) add(LSO_NONE, 0, noneLabel);
    for (uint8_t k : ORDER) {
        if (!(kinds & (1u << k))) continue;
        int cnt = item_count(k);
        for (int x = 0; x < cnt; x++) {
            if ((k == LSO_PAXIS || k == LSO_PBTN) && !pio_src_here(k == LSO_PAXIS, x) && !(k == t && x == i)) continue;   // ezen a lapon nincs ilyen láb
            char b[28]; logic_op_label(k, (uint8_t)x, b, sizeof b);
            if (k == LSO_LOGIC) snprintf(b, sizeof b, "L%d", x + 1);
            add(k, (uint8_t)x, b);
        }
    }
    lv_obj_t* f = choice_field_create(parent, title, s->opt, s->n, cur, src_pick, s);
    lv_obj_add_event_cb(f, src_del, LV_EVENT_DELETE, s);
    return f;
}

void src_field_set(lv_obj_t* f, uint8_t t, uint8_t i) {
    if (!f || choice_field_busy(f)) return;
    // a SrcState a DELETE-esemény felhasználói adata: a mezőhöz tartozó lista
    uint32_t n = lv_obj_get_event_count(f);
    for (uint32_t k = 0; k < n; k++) {
        lv_event_dsc_t* d = lv_obj_get_event_dsc(f, k);
        if (lv_event_dsc_get_cb(d) != src_del) continue;
        SrcState* s = (SrcState*)lv_event_dsc_get_user_data(d);
        for (int j = 0; j < s->n; j++) if (s->t[j] == t && s->i[j] == i) { choice_field_set(f, j); return; }
    }
}

int src_dbg_index(lv_obj_t* f, uint8_t t, uint8_t i) {
    if (!f) return -1;
    uint32_t n = lv_obj_get_event_count(f);
    for (uint32_t k = 0; k < n; k++) {
        lv_event_dsc_t* d = lv_obj_get_event_dsc(f, k);
        if (lv_event_dsc_get_cb(d) != src_del) continue;
        SrcState* s = (SrcState*)lv_event_dsc_get_user_data(d);
        for (int j = 0; j < s->n; j++) if (s->t[j] == t && s->i[j] == i) return j;
    }
    return -1;
}

void wval_text(int v, char* b, size_t n, const char* unit) {
    if (gv_ref(v)) snprintf(b, n, "%sGV%d", v < 0 ? "-" : "", (v < 0 ? -v : v) - GV_REF);
    else snprintf(b, n, "%+d%s", v, unit ? unit : "");
}

WvalRows wval_rows(lv_obj_t* list, const char* title, const char* hint, const NumSpec& spec, int cur, NumCb cb, void* user) {
    WvalRows r;
    GV_OPTS[0] = "A number";
    for (int g = 0; g < GVAR_MAX; g++) {
        char nm[CURVE_NAME + 1] = ""; if (g_m) io_name(g_m->gv[g].name, CURVE_NAME, nm, sizeof nm);
        snprintf(GV_N[1 + g], sizeof GV_N[0], "GV%d", g + 1); snprintf(GV_N[1 + GVAR_MAX + g], sizeof GV_N[0], "-GV%d", g + 1);
        GV_OPTS[1 + g] = GV_N[1 + g]; GV_OPTS[1 + GVAR_MAX + g] = GV_N[1 + GVAR_MAX + g];
    }
    bool gv = gv_ref(cur);
    lv_obj_t* row = row_card(list, title, hint);
    WvState* s = new WvState{ cb, user, nullptr, spec };
    s->num = num_field_create(row, spec, gv ? 0 : cur, cb, user); row_right(s->num);
    if (gv) lv_obj_add_flag(s->num, LV_OBJ_FLAG_HIDDEN);
    r.num = s->num;
    if (gv) { lv_obj_t* l = make_label(row, "", F20, ACC); char b[12]; wval_text(cur, b, sizeof b); lv_label_set_text(l, b); lv_obj_align(l, LV_ALIGN_RIGHT_MID, -24, 0); }
    char t2[40]; snprintf(t2, sizeof t2, "%s from", title);
    lv_obj_t* fr = row_card(list, t2, "A number, or a global variable"); lv_obj_set_style_bg_color(fr, col(SUBROW), 0);
    int pos = 0; if (gv) { int k = (cur < 0 ? -cur : cur) - GV_REF; pos = cur < 0 ? GVAR_MAX + k : k; }
    char ft[48]; snprintf(ft, sizeof ft, "%s source", spec.title ? spec.title : title);
    r.from = choice_field_create(fr, intern(ft), GV_OPTS, 1 + 2 * GVAR_MAX, pos, [](int i, void* u) {
        WvState* st = (WvState*)u;
        int v = i == 0 ? (st->spec.max >= 100 ? 100 : st->spec.max) : (i <= GVAR_MAX ? GV_REF + i : -(GV_REF + i - GVAR_MAX));
        if (i == 0 && st->spec.min == -st->spec.max && strstr(st->spec.title ? st->spec.title : "", "ffset")) v = 0;
        if (st->cb) st->cb(v, st->user);
    }, s);
    row_right(r.from);
    lv_obj_add_event_cb(r.from, wv_del, LV_EVENT_DELETE, s);
    return r;
}

const char* const* curve_opts(bool withNone, bool withInverted, int* n) {
    int k = 0;
    if (withNone) { snprintf(g_cvN[k], sizeof g_cvN[0], "None"); g_cvO[k] = g_cvN[k]; k++; }
    for (int i = 0; i < CURVE_MAX; i++) {
        char nm[CURVE_NAME + 1] = ""; if (g_m) io_name(g_m->curve[i].name, CURVE_NAME, nm, sizeof nm);
        snprintf(g_cvN[k], sizeof g_cvN[0], nm[0] ? "CV%d %s" : "CV%d", i + 1, nm); g_cvO[k] = g_cvN[k]; k++;
    }
    if (withInverted) for (int i = 0; i < CURVE_MAX; i++) { snprintf(g_cvN[k], sizeof g_cvN[0], "!CV%d", i + 1); g_cvO[k] = g_cvN[k]; k++; }
    *n = k; return g_cvO;
}

const char* curveref_text(const WireCurveRef& r, char* b, size_t n) {
    b[0] = 0;
    switch (r.type) {
        case CURVE_EXPO:   if (r.value) snprintf(b, n, "Expo %d", r.value); break;
        case CURVE_DIFF:   if (r.value) snprintf(b, n, "Diff %d", r.value); break;
        case CURVE_FUNC:   if (r.value > 0 && r.value < FN_COUNT) snprintf(b, n, "%s", FN_N[r.value - 1]); break;
        case CURVE_CUSTOM: if (r.value) snprintf(b, n, "%sCV%d", r.value < 0 ? "!" : "", r.value < 0 ? -r.value : r.value); break;
    }
    return b;
}

CurveRows curve_rows(lv_obj_t* list, const char* hint, WireCurveRef cur, CurveCb cb, void* user) {
    CurveRows r;
    CvState* s = new CvState{ cb, user, cur };
    lv_obj_t* row = row_card(list, "Curve", hint);
    r.kind = choice_field_create(row, "Curve kind", CK_N, 5, ck_pos(cur), [](int i, void* u) {
        CvState* st = (CvState*)u; WireCurveRef v{};
        switch (i) {
            case 1: v = { CURVE_EXPO, 30 }; break;
            case 2: v = { CURVE_DIFF, 20 }; break;
            case 3: v = { CURVE_FUNC, FN_X_GT0 }; break;
            case 4: v = { CURVE_CUSTOM, 1 }; break;
            default: v = { CURVE_EXPO, 0 }; break;
        }
        if (st->cb) st->cb(v, st->user);
    }, s);
    row_right(r.kind);
    lv_obj_add_event_cb(r.kind, cv_del, LV_EVENT_DELETE, s);
    int k = ck_pos(cur);
    if (k == 0) return r;
    lv_obj_t* vr = row_card(list, k == 3 ? "Function" : k == 4 ? "Curve" : k == 1 ? "Expo" : "Differential",
                            k == 1 ? "Softer centre (+) / ends (-)" : k == 2 ? "Less travel on one side" : k == 3 ? "Pass part of the input" : "Custom curve (! = mirrored)");
    lv_obj_set_style_bg_color(vr, col(SUBROW), 0);
    if (k == 1 || k == 2) {
        r.val = num_field_create(vr, S_CV, cur.value, [](int32_t v, void* u) {
            CvState* st = (CvState*)u; WireCurveRef x = st->cur; x.value = (int8_t)v; if (st->cb) st->cb(x, st->user); }, s);
    } else if (k == 3) {
        r.val = choice_field_create(vr, "Curve function", FN_N, 6, cur.value - 1, [](int i, void* u) {
            CvState* st = (CvState*)u; if (st->cb) st->cb(WireCurveRef{ CURVE_FUNC, (int8_t)(i + 1) }, st->user); }, s);
    } else {
        int n; const char* const* o = curve_opts(false, true, &n);
        int p = cur.value > 0 ? cur.value - 1 : CURVE_MAX + (-cur.value) - 1;
        r.val = choice_field_create(vr, "Curve number", o, n, p, [](int i, void* u) {
            CvState* st = (CvState*)u; int8_t v = (int8_t)(i < CURVE_MAX ? i + 1 : -(i - CURVE_MAX + 1)); if (st->cb) st->cb(WireCurveRef{ CURVE_CUSTOM, v }, st->user); }, s);
    }
    row_right(r.val);
    return r;
}

} // namespace ui

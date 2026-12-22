#include "curvemini.h"
#include "home.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {
namespace {
constexpr int CW = 464, CH = SY(124), PW = 184, PH = SY(104), PM = 7, NS = 41;
struct Mini {
    const Model* m;
    lv_obj_t *plot, *line, *dot, *io, *hint, *chev;
    lv_point_precise_t pts[NS], ax[2][2], diag[2];
    uint32_t sig = 0xFFFFFFFF;
    char txt[48] = "";
};
inline int mx(int32_t x) { return PM + (int)((int64_t)(x + CRV_RESX) * (PW - 2 * PM) / (2 * CRV_RESX)); }
inline int my(int32_t y) { return PM + (int)((int64_t)(CRV_RESX - y) * (PH - 2 * PM) / (2 * CRV_RESX)); }
inline int32_t clampr(int32_t v) { return v < -CRV_RESX ? -CRV_RESX : (v > CRV_RESX ? CRV_RESX : v); }
lv_obj_t* lineo(lv_obj_t* p, lv_point_precise_t* pts, int n, int w, uint32_t color, lv_opa_t opa) {
    lv_obj_t* l = lv_line_create(p); lv_line_set_points(l, pts, n); lv_obj_set_pos(l, 0, 0);
    lv_obj_set_style_line_width(l, w, 0); lv_obj_set_style_line_color(l, col(color), 0); lv_obj_set_style_line_opa(l, opa, 0);
    lv_obj_set_style_line_rounded(l, true, 0); lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}
uint32_t sig_of(const Model& m, const WireCurveRef& r) {
    uint32_t h = 2166136261u;
    auto mix = [&](const void* p, size_t n) { for (size_t j = 0; j < n; j++) h = (h ^ ((const uint8_t*)p)[j]) * 16777619u; };
    mix(&r, sizeof r);
    if (r.type == CURVE_CUSTOM) { int k = r.value < 0 ? -r.value : r.value; if (k >= 1 && k <= CURVE_MAX) mix(&m.curve[k - 1], sizeof(WireCurve)); }
    return h;
}
Mini* mini_of(lv_obj_t* card) { return card ? (Mini*)lv_obj_get_user_data(card) : nullptr; }

struct Bar { lv_obj_t *fill, *val; char txt[12] = ""; int w; };
} // namespace

int32_t src_live_value(const Model& m, uint8_t t, uint8_t i) {
    const WireFast& f = m.fast;
    auto sw = [](bool on) -> int32_t { return on ? CRV_RESX : -CRV_RESX; };
    switch (t) {
        case LSO_INPUT:   return i < 16 ? f.inp[i] : 0;
        case LSO_AXIS:    return i < LINK_MAX_AXES ? (int32_t)f.axes[i] * CRV_RESX / 32767 : 0;
        case LSO_PAXIS:   return i < LINK_PANEL_SLOTS ? (int32_t)f.pio_val[i] * CRV_RESX / 32767 : 0;
        case LSO_VAXIS:   return (int32_t)home_vax_value(i) * CRV_RESX / 100;
        case LSO_MAX:     return CRV_RESX;
        case LSO_TRIM:    return i < TRIM_MAX ? (int32_t)m.trims.v[i] * CRV_RESX / 100 : 0;
        case LSO_GVAR:    return i < GVAR_MAX ? clampr(m.gv[i].value) : 0;
        case LSO_CHANNEL: return (int32_t)m.chPercent(i) * CRV_RESX / 100;
        case LSO_BUTTON:  return sw(i < 32 && (f.buttons >> i) & 1u);
        case LSO_PBTN:    return sw(i < LINK_PANEL_BTNS && (f.pio_btn >> i) & 1u);
        case LSO_VIRT:    return sw(i < 16 && (home_virt_mask() >> i) & 1u);
        case LSO_LOGIC:   return sw(i < 16 && (f.ls_state >> i) & 1u);
        default:          return 0;
    }
}

lv_obj_t* curve_mini_create(lv_obj_t* list, const Model* m) {
    Mini* s = new Mini(); s->m = m;
    lv_obj_t* card = make_card(list, 0, 0, CW, CH, SY(16));
    lv_obj_set_user_data(card, s);
    lv_obj_add_event_cb(card, [](lv_event_t* e) { delete (Mini*)lv_event_get_user_data(e); }, LV_EVENT_DELETE, s);
    lv_obj_t* t = make_title(card, "Curve preview", F16, TEXT); lv_obj_set_pos(t, 18, SY(14));
    s->io = make_label(card, "", F16, ACC); lv_obj_set_pos(s->io, 18, SY(46));
    s->hint = make_label(card, "", F12, MUTED); lv_obj_set_pos(s->hint, 18, SY(84));
    lv_obj_set_width(s->hint, CW - PW - 40); lv_label_set_long_mode(s->hint, LV_LABEL_LONG_WRAP);
    s->chev = make_label(card, LV_SYMBOL_RIGHT, F16, DIM); lv_obj_set_pos(s->chev, CW - PW - 36, SY(14));
    s->plot = make_plain(card, CW - PW - 12, (CH - PH) / 2, PW, PH);
    lv_obj_set_style_radius(s->plot, R(8), 0); lv_obj_set_style_bg_opa(s->plot, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(s->plot, col(WELL), 0);
    lv_obj_set_style_border_width(s->plot, 1, 0); lv_obj_set_style_border_color(s->plot, col(LINE), 0);
    lv_obj_remove_flag(s->plot, LV_OBJ_FLAG_CLICKABLE);
    s->ax[0][0] = { (lv_value_precise_t)mx(0), 0 }; s->ax[0][1] = { (lv_value_precise_t)mx(0), PH };
    s->ax[1][0] = { 0, (lv_value_precise_t)my(0) }; s->ax[1][1] = { PW, (lv_value_precise_t)my(0) };
    lineo(s->plot, s->ax[0], 2, 1, LINE, LV_OPA_70); lineo(s->plot, s->ax[1], 2, 1, LINE, LV_OPA_70);
    s->diag[0] = { (lv_value_precise_t)mx(-CRV_RESX), (lv_value_precise_t)my(-CRV_RESX) }; s->diag[1] = { (lv_value_precise_t)mx(CRV_RESX), (lv_value_precise_t)my(CRV_RESX) };
    lv_obj_t* d = lineo(s->plot, s->diag, 2, 1, DIM, LV_OPA_70); lv_obj_set_style_line_dash_width(d, 3, 0); lv_obj_set_style_line_dash_gap(d, 4, 0);
    for (int k = 0; k < NS; k++) s->pts[k] = { (lv_value_precise_t)mx(0), (lv_value_precise_t)my(0) };
    s->line = lineo(s->plot, s->pts, NS, 3, ACC, LV_OPA_COVER);
    s->dot = make_plain(s->plot, 0, 0, SY(14), SY(14));
    lv_obj_set_style_radius(s->dot, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_opa(s->dot, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(s->dot, col(PTBG), 0);
    lv_obj_set_style_border_width(s->dot, 3, 0); lv_obj_set_style_border_color(s->dot, col(0xCFF7FF), 0);
    lv_obj_set_style_shadow_width(s->dot, 14, 0); lv_obj_set_style_shadow_color(s->dot, col(ACC), 0); lv_obj_set_style_shadow_opa(s->dot, LV_OPA_60, 0);
    lv_obj_remove_flag(s->dot, LV_OBJ_FLAG_CLICKABLE);
    return card;
}

void curve_mini_set(lv_obj_t* card, const WireCurveRef& r, int32_t x) {
    Mini* s = mini_of(card); if (!s) return;
    const Model& m = *s->m;
    x = clampr(x);
    uint32_t sg = sig_of(m, r);
    if (sg != s->sig) {
        s->sig = sg;
        for (int k = 0; k < NS; k++) {
            int32_t xi = -CRV_RESX + 2 * CRV_RESX * k / (NS - 1);
            s->pts[k] = { (lv_value_precise_t)mx(xi), (lv_value_precise_t)my(clampr(crv_apply(xi, r, m.curve))) };
        }
        lv_line_set_points(s->line, s->pts, NS);
        bool custom = r.type == CURVE_CUSTOM;
        char h[64];
        if (custom) { int k = r.value < 0 ? -r.value : r.value; char nm[CURVE_NAME + 1] = "";
                      if (k >= 1 && k <= CURVE_MAX) io_name(m.curve[k - 1].name, CURVE_NAME, nm, sizeof nm);
                      snprintf(h, sizeof h, "Tap to edit CV%d%s%s%s", k, nm[0] ? " " : "", nm, r.value < 0 ? " (mirrored input)" : ""); }
        else snprintf(h, sizeof h, "The dot is the source right now");
        set_text_if_changed(s->hint, h);
        if (custom) lv_obj_remove_flag(s->chev, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(s->chev, LV_OBJ_FLAG_HIDDEN);
    }
    int32_t y = clampr(crv_apply(x, r, m.curve));
    lv_obj_set_pos(s->dot, mx(x) - 7, my(y) - SY(7));
    auto pc = [](int32_t v) { return (int)((v * 100 + (v >= 0 ? 512 : -512)) / CRV_RESX); };
    snprintf(s->txt, sizeof s->txt, "In %+d%%   >   Out %+d%%", pc(x), pc(y));
    set_text_if_changed(s->io, s->txt);
}
const char* curve_mini_text(lv_obj_t* card) { Mini* s = mini_of(card); return s ? s->txt : ""; }

lv_obj_t* live_bar_create(lv_obj_t* parent, int x, int y, int w) {
    Bar* b = new Bar(); b->w = w;
    lv_obj_t* box = make_plain(parent, x, y, w + 58, SY(24));
    lv_obj_set_user_data(box, b);
    lv_obj_add_event_cb(box, [](lv_event_t* e) { delete (Bar*)lv_event_get_user_data(e); }, LV_EVENT_DELETE, b);
    lv_obj_t* tr = make_plain(box, 0, SY(4), w, SY(16));
    lv_obj_set_style_radius(tr, 8, 0); lv_obj_set_style_bg_opa(tr, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(tr, col(WELL), 0);
    lv_obj_set_style_border_width(tr, 1, 0); lv_obj_set_style_border_color(tr, col(LINE), 0);
    b->fill = make_plain(tr, w / 2, 2, 0, SY(10));
    lv_obj_set_style_radius(b->fill, 5, 0); lv_obj_set_style_bg_opa(b->fill, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(b->fill, col(ACC), 0);
    lv_obj_t* mid = make_plain(tr, w / 2 - 1, 0, 2, SY(16)); lv_obj_set_style_bg_opa(mid, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(mid, col(DIM), 0);
    b->val = make_label(box, "0%", F14, TEXT); lv_obj_set_width(b->val, 54); lv_obj_set_style_text_align(b->val, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(b->val, w + 4, 2);
    return box;
}
void live_bar_set(lv_obj_t* bar, int pct) {
    Bar* b = bar ? (Bar*)lv_obj_get_user_data(bar) : nullptr; if (!b) return;
    if (pct < -100) pct = -100; if (pct > 100) pct = 100;
    int half = (b->w - 4) / 2, len = pct * half / 100;
    if (len >= 0) { lv_obj_set_x(b->fill, b->w / 2); lv_obj_set_width(b->fill, len); }
    else { lv_obj_set_x(b->fill, b->w / 2 + len); lv_obj_set_width(b->fill, -len); }
    snprintf(b->txt, sizeof b->txt, pct ? "%+d%%" : "0%%", pct);
    set_text_if_changed(b->val, b->txt);
}
const char* live_bar_text(lv_obj_t* bar) { Bar* b = bar ? (Bar*)lv_obj_get_user_data(bar) : nullptr; return b ? b->txt : ""; }

} // namespace ui

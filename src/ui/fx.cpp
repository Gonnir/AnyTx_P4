#include "fx.h"
#include "form.h"
#include "theme.h"
#include <string.h>
#include <stdlib.h>

namespace ui {

// ═══════════════════════════════════════════════════════════════════════════════
//  Glitch scan
//  A single, always present, full-screen drawing object on the system layer (lv_layer_sys);
//  draws nothing when idle. During a transition the old picture (g_buf) stays on the side of the line "not swept yet",
//  and only the changed bands are invalidated, so the whole contents are never redrawn at once.
// ═══════════════════════════════════════════════════════════════════════════════
namespace {

FxGrabFn      g_grab = nullptr;
bool          g_on = true;
uint16_t*     g_buf = nullptr;
lv_image_dsc_t g_img;
lv_obj_t*     g_obj = nullptr;
uint32_t      g_frames = 0, g_lastReveal = 0;
int           g_W = SCR_W, g_H = SCR_H;

struct Slice { lv_area_t a; int16_t dx; uint8_t tint; };
const int NSL = 3, NBLIP = 5;
struct State {
    bool active = false; FxKind kind = FX_TAB; lv_area_t r = {};
    int scan = 0;                                   // position of the line (TAB: y, FWD/BACK: x)
    int prog = 0;                                   // 0..1000
    Slice sl[NSL]; int nsl = 0;
    lv_area_t blip[NBLIP]; int nblip = 0;
    uint32_t rnd = 0x9E3779B9u;
} S;

const int GLOW = 18, PAD = 8;                       // a streak of light behind the line; the band around the line (blips, colour shift)

uint32_t rnd() { uint32_t x = S.rnd; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return S.rnd = x; }
int rr(int lo, int hi) { return hi <= lo ? lo : lo + (int)(rnd() % (uint32_t)(hi - lo + 1)); }
bool vert() { return S.kind == FX_TAB; }            // horizontal line, vertical movement

// The part of the old picture still visible
lv_area_t old_area() {
    lv_area_t o = S.r;
    if (S.kind == FX_TAB)       o.y1 = S.scan;
    else if (S.kind == FX_FWD)  o.x1 = S.scan;      // in: the line moves from left to right, the old picture stays on the right
    else                        o.x2 = S.scan;      // out: from right to left, the old picture stays on the left
    return o;
}
bool valid(const lv_area_t& a) { return a.x2 >= a.x1 && a.y2 >= a.y1; }

// The band around the line (light + line + blips) for the given line position
lv_area_t line_band(int s) {
    lv_area_t b = S.r;
    if (vert()) { b.y1 = s - GLOW - 2; b.y2 = s + PAD; }
    else        { b.x1 = s - GLOW - PAD; b.x2 = s + GLOW + PAD; }
    lv_area_t o; if (!lv_area_intersect(&o, &b, &S.r)) { o.x1 = o.y1 = 0; o.x2 = o.y2 = -1; }
    return o;
}
void inval(const lv_area_t& a) { if (g_obj && valid(a)) lv_obj_invalidate_area(g_obj, &a); }

void draw_img(lv_layer_t* layer, const lv_area_t& clip, int dx) {
    lv_area_t c; if (!lv_area_intersect(&c, &clip, &layer->_clip_area)) return;
    lv_area_t keep = layer->_clip_area; layer->_clip_area = c;
    lv_draw_image_dsc_t d; lv_draw_image_dsc_init(&d); d.src = &g_img;
    lv_area_t co = { (int32_t)dx, 0, (int32_t)(g_W - 1 + dx), (int32_t)(g_H - 1) };
    lv_draw_image(layer, &d, &co);
    layer->_clip_area = keep;
}
void draw_fill(lv_layer_t* layer, const lv_area_t& a, uint32_t color, lv_opa_t opa) {
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d); d.bg_color = col(color); d.bg_opa = opa; lv_draw_rect(layer, &d, &a);
}
// Streak of light: from = its end away from the line (transparent), getting stronger towards the line
void draw_glow(lv_layer_t* layer, const lv_area_t& a, bool toward_end, bool hor) {
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.bg_grad.dir = hor ? LV_GRAD_DIR_HOR : LV_GRAD_DIR_VER; d.bg_grad.stops_count = 2;
    d.bg_grad.stops[0].color = col(ACC); d.bg_grad.stops[1].color = col(ACC);
    d.bg_grad.stops[0].opa = toward_end ? LV_OPA_TRANSP : (lv_opa_t)110; d.bg_grad.stops[1].opa = toward_end ? (lv_opa_t)110 : LV_OPA_TRANSP;
    d.bg_grad.stops[0].frac = 0; d.bg_grad.stops[1].frac = 255; d.bg_opa = LV_OPA_COVER;
    lv_draw_rect(layer, &d, &a);
}

void draw_cb(lv_event_t* e) {
    if (!S.active || !g_buf) return;
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t o = old_area();
    if (valid(o)) draw_img(layer, o, 0);
    // shifted "tear" slices on the old picture, some of them coloured
    for (int i = 0; i < S.nsl; i++) {
        lv_area_t a; if (!lv_area_intersect(&a, &S.sl[i].a, &o)) continue;
        draw_img(layer, a, S.sl[i].dx);
        if (S.sl[i].tint) draw_fill(layer, a, S.sl[i].tint == 1 ? ACC : VIO, (lv_opa_t)70);
    }
    const int s = S.scan; lv_area_t a;
    if (vert()) {                                    // from top to bottom: the light is above the line (on the new page)
        a = { S.r.x1, s - GLOW, S.r.x2, s - 1 };              draw_glow(layer, a, true, false);
        a = { S.r.x1, s - 1, S.r.x2, s };                     draw_fill(layer, a, ACC, LV_OPA_COVER);
        a = { S.r.x1, s + 3, S.r.x2, s + 4 };                 draw_fill(layer, a, VIO, (lv_opa_t)190);   // colour shift
    } else if (S.kind == FX_BACK) {                  // out (back): from right to left, the light is to the right of the line
        a = { s + 1, S.r.y1, s + GLOW, S.r.y2 };              draw_glow(layer, a, false, true);
        a = { s, S.r.y1, s + 1, S.r.y2 };                     draw_fill(layer, a, ACC, LV_OPA_COVER);
        a = { s - 5, S.r.y1, s - 4, S.r.y2 };                 draw_fill(layer, a, VIO, (lv_opa_t)190);
    } else {                                         // in: from left to right, the light is to the left of the line
        a = { s - GLOW, S.r.y1, s - 1, S.r.y2 };              draw_glow(layer, a, true, true);
        a = { s - 1, S.r.y1, s, S.r.y2 };                     draw_fill(layer, a, ACC, LV_OPA_COVER);
        a = { s + 4, S.r.y1, s + 5, S.r.y2 };                 draw_fill(layer, a, VIO, (lv_opa_t)190);
    }
    for (int i = 0; i < S.nblip; i++) draw_fill(layer, S.blip[i], i & 1 ? TEXT : ACC, (lv_opa_t)(i & 1 ? 200 : 255));   // "data flashes" on the line
}

void make_glitch() {
    for (int i = 0; i < S.nsl; i++) inval(S.sl[i].a);
    S.nsl = 0;
    lv_area_t o = old_area();
    if (S.prog < 820 && valid(o)) {
        for (int i = 0; i < NSL; i++) {
            Slice& q = S.sl[S.nsl]; int h = rr(2, 9);
            if (vert()) {                            // within 160 px below the line
                int y = rr(o.y1 + 6, o.y1 + 160); if (y + h > o.y2) continue;
                int x = rr(o.x1, o.x2 - 60), w = rr(60, 300);
                q.a = { x, y, x + w > o.x2 ? o.x2 : x + w, y + h };
            } else {
                int y = rr(o.y1, o.y2 - h); q.a = { o.x1, y, o.x2, y + h };
            }
            q.dx = (int16_t)(rr(8, 28) * ((rnd() & 1) ? 1 : -1)); q.tint = (uint8_t)(rnd() % 3);
            S.nsl++;
        }
    }
    for (int i = 0; i < S.nsl; i++) inval(S.sl[i].a);
    // blips along the line (inside the line band, no separate invalidation needed)
    S.nblip = 0;
    for (int i = 0; i < NBLIP; i++) {
        lv_area_t& b = S.blip[S.nblip];
        if (vert()) { int x = rr(S.r.x1, S.r.x2 - 40), w = rr(8, 40), y = S.scan + rr(-6, 4); b = { x, y, x + w, y + 2 }; }
        else        { int y = rr(S.r.y1, S.r.y2 - 40), hh = rr(8, 40), x = S.scan + rr(-5, 4); b = { x, y, x + 2, y + hh }; }
        lv_area_t c; if (lv_area_intersect(&c, &b, &S.r)) { b = c; S.nblip++; }
    }
}

int scan_for(int p) {
    if (S.kind == FX_TAB) return S.r.y1 + (int)((int64_t)(S.r.y2 - S.r.y1 + 1 + GLOW) * p / 1000);
    if (S.kind == FX_BACK) return S.r.x2 - (int)((int64_t)(S.r.x2 - S.r.x1 + 1 + GLOW) * p / 1000);
    return S.r.x1 + (int)((int64_t)(S.r.x2 - S.r.x1 + 1 + GLOW) * p / 1000);
}

void anim_cb(void*, int32_t v) {
    if (!S.active) return;
    int prev = S.scan;
    S.prog = v; S.scan = scan_for(v); g_frames++;
    // the band between the old and the new line position + the two line bands
    lv_area_t a = line_band(prev), b = line_band(S.scan), u;
    lv_area_join(&u, &a, &b); lv_area_t c; if (lv_area_intersect(&c, &u, &S.r)) inval(c);
    make_glitch();
}
void anim_done(lv_anim_t*) {
    if (!S.active) return;
    inval(line_band(S.scan)); for (int i = 0; i < S.nsl; i++) inval(S.sl[i].a);
    lv_area_t o = old_area(); inval(o);
    S.active = false; S.nsl = 0; S.nblip = 0;
}

bool ensure_obj() {
    if (g_obj && lv_obj_is_valid(g_obj)) return true;
    lv_display_t* d = lv_display_get_default(); if (!d) return false;
    g_W = lv_display_get_horizontal_resolution(d); g_H = lv_display_get_vertical_resolution(d);
    if (!g_buf) {
        g_buf = (uint16_t*)lv_malloc((size_t)g_W * g_H * 2);
        if (!g_buf) return false;
        memset(&g_img, 0, sizeof g_img);
        g_img.header.magic = LV_IMAGE_HEADER_MAGIC; g_img.header.cf = LV_COLOR_FORMAT_RGB565;
        g_img.header.w = (uint32_t)g_W; g_img.header.h = (uint32_t)g_H; g_img.header.stride = (uint32_t)g_W * 2;
        g_img.data = (const uint8_t*)g_buf; g_img.data_size = (uint32_t)g_W * g_H * 2;
    }
    g_obj = lv_obj_create(lv_layer_sys());          // on the system layer: does not disturb the window detection of the top layer (nav, modal)
    lv_obj_remove_style_all(g_obj);
    lv_obj_set_pos(g_obj, 0, 0); lv_obj_set_size(g_obj, g_W, g_H);
    lv_obj_remove_flag(g_obj, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE));
    lv_obj_add_flag(g_obj, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_add_event_cb(g_obj, draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
    return true;
}

// ── decoding of the title ──
struct Dec { lv_obj_t* lbl; char fin[72]; uint8_t step; };
const int NDEC = 4, DEC_STEPS = 7;
Dec g_dec[NDEC]; int g_ndec = 0; lv_timer_t* g_decTm = nullptr;
struct Recent { lv_obj_t* lbl; uint32_t t; };
Recent g_recent[NDEC]; int g_nrec = 0;
const char GLYPHS[] = "#$%&*+<>/=?@01ABCDEFHKNXZ";

void dec_tick(lv_timer_t*) {
    char b[72];
    for (int i = 0; i < g_ndec;) {
        Dec& d = g_dec[i];
        if (!lv_obj_is_valid(d.lbl)) { g_dec[i] = g_dec[--g_ndec]; continue; }
        d.step++;
        if (d.step >= DEC_STEPS) { lv_label_set_text(d.lbl, d.fin); g_dec[i] = g_dec[--g_ndec]; continue; }
        int n = (int)strlen(d.fin), keep = n * d.step / DEC_STEPS;
        for (int k = 0; k < n; k++) b[k] = (k < keep || d.fin[k] == ' ') ? d.fin[k] : GLYPHS[rnd() % (sizeof(GLYPHS) - 1)];
        b[n] = 0; lv_label_set_text(d.lbl, b);
        i++;
    }
    if (!g_ndec && g_decTm) { lv_timer_delete(g_decTm); g_decTm = nullptr; }
}
void dec_start(lv_obj_t* lbl, const char* fin) {
    for (int i = 0; i < g_ndec; i++) if (g_dec[i].lbl == lbl) { strncpy(g_dec[i].fin, fin, sizeof g_dec[i].fin - 1); g_dec[i].step = 0; return; }
    if (g_ndec >= NDEC || strlen(fin) >= sizeof g_dec[0].fin) { lv_label_set_text(lbl, fin); return; }
    Dec& d = g_dec[g_ndec++]; d.lbl = lbl; d.step = 0; strncpy(d.fin, fin, sizeof d.fin - 1); d.fin[sizeof d.fin - 1] = 0;
    if (!g_decTm) g_decTm = lv_timer_create(dec_tick, 24, nullptr);
    // the first frame immediately: a random character in place of every letter
    char b[72]; int n = (int)strlen(d.fin);
    for (int k = 0; k < n; k++) b[k] = d.fin[k] == ' ' ? ' ' : GLYPHS[rnd() % (sizeof(GLYPHS) - 1)];
    b[n] = 0; lv_label_set_text(lbl, b);
}
} // namespace

void fx_set_grabber(FxGrabFn fn) { g_grab = fn; }
static bool g_want = true, g_hold = false;
static void fx_apply() { g_on = g_want && !g_hold; if (!g_on) fx_finish(); }
void fx_enable(bool on) { g_want = on; fx_apply(); }
void fx_hold(bool hold) { g_hold = hold; fx_apply(); }
bool fx_enabled() { return g_want; }
bool fx_busy() { return S.active; }
uint32_t fx_dbg_frames() { return g_frames; }
int fx_dbg_scan() { return S.active ? S.scan : -1; }

void fx_finish() {
    if (!S.active) return;
    lv_anim_delete(&S, anim_cb);
    anim_done(nullptr);
}

void fx_reveal(lv_obj_t* shown, FxKind k) {
    if (!g_on || !g_grab || !shown) return;
    g_lastReveal = lv_tick_get();
    // decoding the titles set in this handler (just now)
    for (int i = 0; i < g_nrec; i++)
        if (lv_obj_is_valid(g_recent[i].lbl) && lv_tick_elaps(g_recent[i].t) <= 3) dec_start(g_recent[i].lbl, lv_label_get_text(g_recent[i].lbl));
    g_nrec = 0;
    if (S.active) fx_finish();
    if (!ensure_obj()) return;
    lv_obj_update_layout(shown);
    lv_area_t r; lv_obj_get_coords(shown, &r);
    lv_area_t scr = { 0, 0, g_W - 1, g_H - 1 };
    if (!lv_area_intersect(&r, &r, &scr) || lv_area_get_width(&r) < 40 || lv_area_get_height(&r) < 40) return;
    // the display still shows the OLD picture (the new state has not been drawn yet): that is what we take over
    if (!g_grab(g_buf, r.y1, r.y2)) return;
    lv_image_cache_drop(&g_img);
    S.active = true; S.kind = k; S.r = r; S.prog = 0; S.nsl = 0; S.nblip = 0; S.rnd ^= lv_tick_get() * 2654435761u | 1u;
    S.scan = scan_for(0);
    lv_anim_t a; lv_anim_init(&a);
    lv_anim_set_var(&a, &S); lv_anim_set_exec_cb(&a, anim_cb);
    lv_anim_set_values(&a, 0, 1000); lv_anim_set_duration(&a, k == FX_TAB ? 190 : 170);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, anim_done);
    lv_anim_start(&a);
    inval(S.r);                                      // (the new page is invalid anyway; this is the first frame of the old picture)
}

void fx_title(lv_obj_t* lbl, const char* up) {
    for (int i = 0; i < g_ndec; i++) if (g_dec[i].lbl == lbl) { if (strcmp(g_dec[i].fin, up)) dec_start(lbl, up); return; }
    if (g_on && g_grab && (S.active && lv_tick_elaps(g_lastReveal) < 60)) { if (lv_tick_elaps(g_lastReveal) <= 3 || strcmp(lv_label_get_text(lbl), up)) dec_start(lbl, up); return; }
    if (strcmp(lv_label_get_text(lbl), up)) lv_label_set_text(lbl, up);
    if (!g_on) return;
    // remembered (even if it did not change): if a transition starts in the same handler, this is the title of the new page
    for (int i = 0; i < g_nrec; i++) if (g_recent[i].lbl == lbl) { g_recent[i].t = lv_tick_get(); return; }
    if (g_nrec < NDEC) g_recent[g_nrec++] = { lbl, lv_tick_get() };
    else { memmove(g_recent, g_recent + 1, sizeof(Recent) * (NDEC - 1)); g_recent[NDEC - 1] = { lbl, lv_tick_get() }; }
}

static void tx_cb(void* o, int32_t v) { lv_obj_set_style_translate_x((lv_obj_t*)o, v, 0); }
void fx_slide_indicator(lv_obj_t* ind, int dx) {
    lv_anim_delete(ind, tx_cb);
    if (!g_on || !dx) { lv_obj_set_style_translate_x(ind, 0, 0); return; }
    lv_anim_t a; lv_anim_init(&a);
    lv_anim_set_var(&a, ind); lv_anim_set_exec_cb(&a, tx_cb);
    lv_anim_set_values(&a, dx, 0); lv_anim_set_duration(&a, 180);
    lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
    tx_cb(ind, dx); lv_anim_start(&a);
}

namespace { lv_obj_t* g_fl = nullptr; uint32_t g_flCol = 0; int g_flStep = 0; lv_timer_t* g_flTm = nullptr; }
static void fl_tick(lv_timer_t*) {
    if (!g_fl || !lv_obj_is_valid(g_fl) || ++g_flStep >= 4) {
        if (g_fl && lv_obj_is_valid(g_fl)) lv_obj_set_style_text_color(g_fl, col(g_flCol), 0);
        g_fl = nullptr; if (g_flTm) { lv_timer_delete(g_flTm); g_flTm = nullptr; } return;
    }
    lv_obj_set_style_text_color(g_fl, col(g_flStep & 1 ? g_flCol : VIO), 0);
}
void fx_flicker(lv_obj_t* o, uint32_t final_color) {
    // (the caller has already set the previous target's colour: that is not written back)
    if (!g_on) { lv_obj_set_style_text_color(o, col(final_color), 0); return; }
    g_fl = o; g_flCol = final_color; g_flStep = 0;
    lv_obj_set_style_text_color(o, col(VIO), 0);
    if (!g_flTm) g_flTm = lv_timer_create(fl_tick, 40, nullptr);
}

} // namespace ui

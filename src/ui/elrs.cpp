#include "elrs.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "textkb.h"
#include <stdio.h>
#include <string.h>

namespace ui {

enum PT : uint8_t { T_UINT8 = 0, T_INT8, T_UINT16, T_INT16, T_UINT32, T_INT32, T_UINT64, T_INT64, T_FLOAT, T_SELECT, T_STRING, T_FOLDER, T_INFO, T_COMMAND, T_VTX };
enum View { V_LIST = 0, V_NUM, V_CMD };

namespace {
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr, *status = nullptr, *refresh = nullptr;
    // lista
    lv_obj_t *list = nullptr, *emptyCard = nullptr;
    static const int MAXR = 40;
    lv_obj_t *row[MAXR] = {}, *rowBtn[MAXR] = {}, *rowVal[MAXR] = {}, *rowHint[MAXR] = {}; uint8_t rowId[MAXR] = {}; int nrows = 0;
    uint32_t sig = 0xFFFFFFFF;
    uint8_t stack[4] = {}; int depth = 0; uint8_t folder = 0;
    // számszerkesztő
    lv_obj_t *numPage = nullptr, *numF = nullptr, *numRange = nullptr, *sendBtn = nullptr, *cancelBtn = nullptr; uint8_t numField = 0; int32_t numVal = 0;
    NumSpec spec{}; char unit[16] = {};
    // parancs
    lv_obj_t *cmdPage = nullptr, *cmdDot = nullptr, *cmdStatus = nullptr, *cmdText = nullptr, *cmdClose = nullptr; uint8_t cmdField = 0;
    int view = V_LIST; bool open = false;
} c;

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
const WireElrsParam* P(int id) { return id > 0 && id < MODEL_MAX_ELRS && c.m->elrs_valid[id] ? &c.m->elrs[id] : nullptr; }
bool is_num(uint8_t t) { return t <= T_INT32 || t == T_FLOAT; }

void fmt_num(int32_t v, uint8_t dec, char* b, size_t n) {
    if (!dec) { snprintf(b, n, "%ld", (long)v); return; }
    long div = 1; for (int i = 0; i < dec && i < 6; i++) div *= 10;
    long a = v < 0 ? -(long)v : (long)v;
    snprintf(b, n, "%s%ld.%0*ld", v < 0 ? "-" : "", a / div, dec, a % div);
}
void option_at(const char* list, int idx, char* out, size_t n) {
    out[0] = 0; const char* s = list; if (!s) return;
    for (int k = 0; k < idx && *s; k++) { while (*s && *s != ';') s++; if (*s == ';') s++; }
    size_t k = 0; while (*s && *s != ';' && k + 1 < n) out[k++] = *s++; out[k] = 0;
}
int option_count(const char* list) { if (!list || !*list) return 0; int n = 1; for (const char* s = list; *s; s++) if (*s == ';') n++; return n; }

// az érték szövege a sorban
void value_text(const WireElrsParam& p, char* b, size_t n) {
    char t[24];
    switch (p.type) {
        case T_SELECT: option_at(p.text, p.value, b, n); return;
        case T_STRING: case T_INFO: snprintf(b, n, "%s", p.text); return;
        case T_FOLDER: case T_COMMAND: b[0] = 0; return;
        default:
            if (is_num(p.type)) { fmt_num(p.value, p.type == T_FLOAT ? p.decimals : 0, t, sizeof t); snprintf(b, n, "%s%s%s", t, p.text[0] ? " " : "", p.text); return; }
            b[0] = 0;
    }
}

void write_value(uint8_t field, int32_t v) { WireElrsWrite w{}; w.field_id = field; w.kind = 0; w.value = v; c.link->elrsWrite(w); }
void write_str(uint8_t field, const char* s) { WireElrsWrite w{}; w.field_id = field; w.kind = 1; strncpy(w.str, s, sizeof w.str - 1); c.link->elrsWrite(w); }
void write_cmd(uint8_t field) { WireElrsWrite w{}; w.field_id = field; w.kind = 2; w.value = 1; c.link->elrsWrite(w); }

void set_view(int v);
void rebuild();

// ── műveletek ──
char optBuf[24][20]; const char* optPtr[24];
void sel_cb(int idx, void* u) { write_value((uint8_t)(intptr_t)u, idx); }
void str_cb(bool ok, const char* text, void* u) {
    if (!ok) return; char t[24]; strncpy(t, text, sizeof t - 1); t[sizeof t - 1] = 0;
    int e = (int)strlen(t); while (e > 0 && t[e - 1] == ' ') t[--e] = 0;
    write_str((uint8_t)(intptr_t)u, t);
}
void cmd_confirm(bool ok, void* u) {
    if (!ok) return; c.cmdField = (uint8_t)(intptr_t)u; write_cmd(c.cmdField); set_view(V_CMD);
}
void num_changed(int32_t v, void*) { c.numVal = v; }
void open_num(const WireElrsParam& p) {
    if (c.numF) { lv_obj_delete(c.numF); c.numF = nullptr; }
    c.numField = p.field_id; c.numVal = p.value;
    snprintf(c.unit, sizeof c.unit, "%s", p.text);
    int32_t step = p.step > 0 ? p.step : 1; if (p.type != T_FLOAT && step > 1) step = 1;
    c.spec = NumSpec{ p.vmin, p.vmax > p.vmin ? p.vmax : p.vmin + 1, step, (uint8_t)(p.type == T_FLOAT ? p.decimals : 0), c.unit, "ELRS value" };
    c.numF = num_field_create(c.numPage, c.spec, p.value, num_changed, nullptr);
    lv_obj_align(c.numF, LV_ALIGN_TOP_MID, 0, SY(18));
    char lo[16], hi[16], b[64]; fmt_num(c.spec.min, c.spec.decimals, lo, sizeof lo); fmt_num(c.spec.max, c.spec.decimals, hi, sizeof hi);
    snprintf(b, sizeof b, "Allowed range  %s to %s %s", lo, hi, c.unit); set_text_if_changed(c.numRange, b);
    char t[24]; snprintf(t, sizeof t, "%s", p.name); set_title(c.title, t);
    set_view(V_NUM);
}
void send_click(lv_event_t*) { write_value(c.numField, c.numVal); set_view(V_LIST); }
void cancel_click(lv_event_t*) { set_view(V_LIST); }
void cmd_close_click(lv_event_t*) { set_view(V_LIST); }

void row_click(lv_event_t* e) {
    int id = (int)(intptr_t)lv_event_get_user_data(e); const WireElrsParam* p = P(id); if (!p) return;
    switch (p->type) {
        case T_FOLDER:
            if (c.depth < 4) { c.stack[c.depth++] = c.folder; c.folder = (uint8_t)id; rebuild(); }
            break;
        case T_SELECT: {
            int n = option_count(p->text); if (n > 24) n = 24;
            for (int i = 0; i < n; i++) { option_at(p->text, i, optBuf[i], sizeof optBuf[i]); optPtr[i] = optBuf[i]; }
            choice_sheet_open(p->name, optPtr, n, p->value < 0 || p->value >= n ? 0 : p->value, sel_cb, (void*)(intptr_t)id);
            break; }
        case T_STRING: textkb_open(p->name, p->text, p->vmax > 0 && p->vmax < 22 ? (int)p->vmax : 21, str_cb, (void*)(intptr_t)id); break;
        case T_COMMAND: {
            char t[40]; snprintf(t, sizeof t, "%s", p->name);
            dialog_confirm(t, "Send this command to the ELRS module?", "Send", ACC, false, cmd_confirm, (void*)(intptr_t)id);
            break; }
        case T_INFO: case T_VTX: break;
        default: if (is_num(p->type)) open_num(*p); break;
    }
}

void back_click(lv_event_t*) {
    if (c.view != V_LIST) { set_view(V_LIST); return; }
    if (c.depth > 0) { c.folder = c.stack[--c.depth]; rebuild(); return; }
    elrs_close(); if (c.onBack) c.onBack();
}
void refresh_click(lv_event_t*) { c.link->elrsRequest(0); toast(LV_SYMBOL_REFRESH "  Reading module parameters", ACC); }

uint32_t signature() {
    uint32_t h = 2166136261u; h = (h ^ c.folder) * 16777619u;
    for (int i = 1; i < MODEL_MAX_ELRS; i++) {
        const WireElrsParam* p = P(i); if (!p || p->parent != c.folder || p->hidden) continue;
        h = (h ^ (uint32_t)i) * 16777619u; h = (h ^ p->type) * 16777619u;
        for (const char* s = p->name; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    }
    return h;
}

const char* cmd_label(uint8_t s) {
    switch (s) { case 0: return "Ready"; case 1: return "Starting..."; case 2: return "In progress"; case 3: return "Confirmed"; case 4: return "Cancelled"; default: return "Timed out"; }
}
uint32_t cmd_color(uint8_t s) { return s == 3 ? OK : (s == 4 || s > 4) ? BAD : (s == 0 ? MUTED : WARN); }

void update_status() {
    const Model& m = *c.m; char b[40]; uint32_t colr = MUTED;
    if (!m.flag(LF_MODULE)) { snprintf(b, sizeof b, "No module"); colr = BAD; }
    else if (m.have_slow && m.slow.elrs_total && m.slow.elrs_count < m.slow.elrs_total) { snprintf(b, sizeof b, "Reading %u / %u", m.slow.elrs_count, m.slow.elrs_total); colr = WARN; }
    else { snprintf(b, sizeof b, LV_SYMBOL_OK "  %u fields", m.have_slow ? m.slow.elrs_count : 0); colr = OK; }
    set_text_if_changed(c.status, b); lv_obj_set_style_text_color(c.status, col(colr), 0);
}

void update_values() {
    for (int i = 0; i < c.nrows; i++) {
        const WireElrsParam* p = P(c.rowId[i]); if (!p) continue;
        char b[72]; value_text(*p, b, sizeof b);
        if (c.rowVal[i]) set_text_if_changed(c.rowVal[i], b);
        if (p->type == T_COMMAND && c.rowHint[i]) set_text_if_changed(c.rowHint[i], p->text[0] ? p->text : (p->cmd_status ? cmd_label(p->cmd_status) : "Tap Run to send"));
    }
}

void rebuild() {
    lv_obj_clean(c.list); c.nrows = 0; c.emptyCard = nullptr; c.sig = signature();
    const WireElrsParam* fp = P(c.folder);
    set_title(c.title, c.folder && fp ? fp->name : "ELRS Setup");
    for (int i = 1; i < MODEL_MAX_ELRS && c.nrows < Ctx::MAXR; i++) {
        const WireElrsParam* p = P(i); if (!p || p->parent != c.folder || p->hidden || p->type == T_VTX) continue;
        int k = c.nrows; c.rowId[k] = (uint8_t)i; c.rowVal[k] = c.rowBtn[k] = c.rowHint[k] = nullptr;
        bool cmd = p->type == T_COMMAND;
        lv_obj_t* r = row_card(c.list, p->name, cmd ? "" : nullptr, cmd ? &c.rowHint[k] : nullptr);
        lv_obj_t* t = lv_obj_get_child(r, 0); lv_label_set_long_mode(t, LV_LABEL_LONG_DOT); lv_obj_set_width(t, 180);
        if (cmd) lv_obj_set_width(c.rowHint[k], 240);
        c.row[k] = r;
        switch (p->type) {
            case T_FOLDER: { lv_obj_t* a = make_label(r, LV_SYMBOL_RIGHT, F20, ACC); lv_obj_align(a, LV_ALIGN_RIGHT_MID, -18, 0); break; }
            case T_INFO: { c.rowVal[k] = make_label(r, "", F16, MUTED); lv_label_set_long_mode(c.rowVal[k], LV_LABEL_LONG_DOT); lv_obj_set_size(c.rowVal[k], 250, LH(20)); lv_obj_set_style_text_align(c.rowVal[k], LV_TEXT_ALIGN_RIGHT, 0); lv_obj_align(c.rowVal[k], LV_ALIGN_RIGHT_MID, -18, 0); break; }
            case T_COMMAND: { c.rowBtn[k] = pill_button(r, LV_SYMBOL_PLAY "  Run", 110, ACC); row_right(c.rowBtn[k]); break; }
            default: {
                c.rowVal[k] = make_label(r, "", F16, ACC); lv_label_set_long_mode(c.rowVal[k], LV_LABEL_LONG_DOT); lv_obj_set_size(c.rowVal[k], 150, LH(20));
                lv_obj_set_style_text_align(c.rowVal[k], LV_TEXT_ALIGN_RIGHT, 0); lv_obj_align(c.rowVal[k], LV_ALIGN_RIGHT_MID, -112, 0);
                c.rowBtn[k] = pill_button(r, p->type == T_SELECT ? "Change" : "Edit", 96, 0, SY(40)); row_right(c.rowBtn[k]); break; }
        }
        if (p->type != T_INFO) { make_pressable(r, SEL); lv_obj_add_event_cb(r, row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i); if (c.rowBtn[k]) lv_obj_add_event_cb(c.rowBtn[k], row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i); }
        c.nrows++;
    }
    if (c.nrows == 0) {
        bool mod = c.m->flag(LF_MODULE);
        c.emptyCard = row_card(c.list, mod ? "Reading parameters..." : "No ELRS module found", mod ? "The module is being queried" : "Check the wiring and that the module is powered");
        lv_obj_t* h = lv_obj_get_child(c.emptyCard, 1); if (h) lv_obj_set_width(h, 420);
    }
    update_values(); lv_obj_scroll_to_y(c.list, 0, LV_ANIM_OFF); fx_reveal(c.list, FX_FWD);
}

void set_view(int v) {
    c.view = v; vis(c.list, v == V_LIST); vis(c.numPage, v == V_NUM); vis(c.cmdPage, v == V_CMD);
    vis(c.refresh, v == V_LIST);
    if (v == V_LIST) { const WireElrsParam* fp = P(c.folder); set_title(c.title, c.folder && fp ? fp->name : "ELRS Setup"); if (signature() != c.sig) rebuild(); else update_values(); }
    if (v == V_CMD) { const WireElrsParam* p = P(c.cmdField); set_title(c.title, p ? p->name : "Command"); elrs_refresh(); }
    if (v == V_NUM) fx_reveal(c.numPage, FX_FWD); else if (v == V_CMD) fx_reveal(c.cmdPage, FX_FWD);
}
} // namespace

void elrs_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // csak a hivatkozások: az oldal az első megnyitáskor épül fel (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "ELRS Setup", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12)); lv_label_set_long_mode(c.title, LV_LABEL_LONG_DOT); lv_obj_set_width(c.title, 150);
    c.refresh = pill_button(c.page, LV_SYMBOL_REFRESH, 48, 0, SY(36)); lv_obj_set_pos(c.refresh, 284, SY(6)); lv_obj_add_event_cb(c.refresh, refresh_click, LV_EVENT_CLICKED, nullptr);
    c.status = make_label(c.page, "", F14, MUTED); lv_obj_set_size(c.status, 130, LH(18)); lv_obj_set_pos(c.status, 340, SY(16)); lv_obj_set_style_text_align(c.status, LV_TEXT_ALIGN_RIGHT, 0);
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);

    c.numPage = make_plain(c.page, 0, HEAD_H, SCR_W, CONTENT_H - HEAD_H); vis(c.numPage, false);
    c.numRange = make_label(c.numPage, "", F14, MUTED); lv_obj_align(c.numRange, LV_ALIGN_TOP_MID, 0, SY(82));
    c.cancelBtn = pill_button(c.numPage, "Cancel", 150, 0); lv_obj_add_flag(c.cancelBtn, LV_OBJ_FLAG_USER_2); lv_obj_align(c.cancelBtn, LV_ALIGN_BOTTOM_MID, -90, -SY(16)); lv_obj_add_event_cb(c.cancelBtn, cancel_click, LV_EVENT_CLICKED, nullptr);
    c.sendBtn = pill_button(c.numPage, LV_SYMBOL_UPLOAD "  Send", 150, OK); lv_obj_align(c.sendBtn, LV_ALIGN_BOTTOM_MID, 90, -SY(16)); lv_obj_add_event_cb(c.sendBtn, send_click, LV_EVENT_CLICKED, nullptr);

    c.cmdPage = make_plain(c.page, 0, HEAD_H, SCR_W, CONTENT_H - HEAD_H); vis(c.cmdPage, false);
    lv_obj_t* card = make_card(c.cmdPage, 8, SY(10), 464, SY(100), SY(18));
    c.cmdDot = lv_obj_create(card); lv_obj_remove_style_all(c.cmdDot); lv_obj_set_size(c.cmdDot, SY(16), SY(16)); lv_obj_set_style_radius(c.cmdDot, 8, 0); lv_obj_set_style_bg_opa(c.cmdDot, LV_OPA_COVER, 0); lv_obj_align(c.cmdDot, LV_ALIGN_LEFT_MID, 22, -SY(14));
    c.cmdStatus = make_label(card, "", F24, TEXT); lv_obj_align(c.cmdStatus, LV_ALIGN_LEFT_MID, 50, -SY(14));
    c.cmdText = make_label(card, "", F16, MUTED); lv_label_set_long_mode(c.cmdText, LV_LABEL_LONG_DOT); lv_obj_set_size(c.cmdText, 420, LH(20)); lv_obj_align(c.cmdText, LV_ALIGN_LEFT_MID, 22, SY(26));
    c.cmdClose = pill_button(c.cmdPage, "Close", 180, ACC); lv_obj_align(c.cmdClose, LV_ALIGN_BOTTOM_MID, 0, -SY(14)); lv_obj_add_event_cb(c.cmdClose, cmd_close_click, LV_EVENT_CLICKED, nullptr);
}

void elrs_refresh() {
    if (!c.open) return;
    update_status();
    if (c.view == V_LIST) { if (signature() != c.sig) rebuild(); else update_values(); }
    else if (c.view == V_CMD) {
        const WireElrsParam* p = P(c.cmdField); if (!p) return;
        set_text_if_changed(c.cmdStatus, cmd_label(p->cmd_status)); set_text_if_changed(c.cmdText, p->text);
        lv_obj_set_style_bg_color(c.cmdDot, col(cmd_color(p->cmd_status)), 0);
    } else if (c.view == V_NUM && !P(c.numField)) set_view(V_LIST);
}
void elrs_open() {
    c.open = true; c.depth = 0; c.folder = 0; c.sig = 0xFFFFFFFF; vis(c.page, true);
    c.link->elrsRequest(0); set_view(V_LIST); rebuild(); update_status();
}
void elrs_close() { if (!c.open) return; c.open = false; vis(c.page, false); }
bool elrs_is_open() { return c.open; }

lv_obj_t* elrs_dbg_back() { return c.back; }
void elrs_update() { static uint32_t last = 0; if (!c.open || lv_tick_get() - last < 250) return; last = lv_tick_get(); update_status(); }
lv_obj_t* elrs_dbg_row(int id) { for (int i = 0; i < c.nrows; i++) if (c.rowId[i] == id) return c.row[i]; return nullptr; }
lv_obj_t* elrs_dbg_row_button(int id) { for (int i = 0; i < c.nrows; i++) if (c.rowId[i] == id) return c.rowBtn[i] ? c.rowBtn[i] : c.row[i]; return nullptr; }
lv_obj_t* elrs_dbg_send() { return c.sendBtn; }
lv_obj_t* elrs_dbg_cancel() { return c.cancelBtn; }
lv_obj_t* elrs_dbg_cmd_close() { return c.cmdClose; }
lv_obj_t* elrs_dbg_refresh() { return c.refresh; }
int       elrs_dbg_view() { return c.view; }
int       elrs_dbg_depth() { return c.depth; }
int       elrs_dbg_rows() { return c.nrows; }

} // namespace ui

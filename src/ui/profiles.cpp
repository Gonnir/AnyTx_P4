#include "profiles.h"
#include "fx.h"
#include "home.h"
#include "theme.h"
#include "widgets.h"
#include "textkb.h"
#include <stdio.h>
#include <string.h>

namespace ui {

static const uint16_t SLOT_VID = 0xFFF0;   // a kézi "Slot" profilok fenntartott VID-je (profiles.h az eredetiben)

namespace {
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr;
    lv_obj_t *list = nullptr, *saveBtn = nullptr, *saveHint = nullptr, *newBtn = nullptr, *row[MODEL_MAX_PROFILES] = {}, *rowT[MODEL_MAX_PROFILES] = {}, *rowH[MODEL_MAX_PROFILES] = {}, *rowTag[MODEL_MAX_PROFILES] = {}, *empty = nullptr;
    lv_obj_t *detail = nullptr, *dInfo = nullptr, *loadBtn = nullptr, *renBtn = nullptr, *delBtn = nullptr, *loadHint = nullptr;
    int sel = -1; bool open = false;
    uint16_t selVid = 0, selPid = 0; char selName[LINK_PROFILE_NAME + 1] = {};
} c;

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
void show_list(); void show_detail(int i);

int active_index() { for (int i = 0; i < c.m->prof_count; i++) if (c.m->prof_list[i].active) return i; return -1; }
WireProfCmd make_cmd(uint8_t op, uint16_t vid, uint16_t pid, const char* name) {
    WireProfCmd w{}; w.op = op; w.vid = vid; w.pid = pid; if (name) strncpy(w.name, name, sizeof w.name - 1); return w;
}
void send(const WireProfCmd& w) { c.link->profileCmd(w); c.link->requestProfileList(); }

void save_click(lv_event_t*) {
    int a = active_index();
    if (a < 0) { toast(LV_SYMBOL_WARNING "  No active profile - use Save as new", WARN); return; }
    send(make_cmd(PROF_SAVE_ACTIVE, c.m->prof_list[a].vid, c.m->prof_list[a].pid, nullptr));
}
void new_done(bool ok, const char* text, void*) {
    if (!ok) return;
    char n[LINK_PROFILE_NAME]; strncpy(n, text, sizeof n - 1); n[sizeof n - 1] = 0;
    int e = (int)strlen(n); while (e > 0 && n[e - 1] == ' ') n[--e] = 0;              // záró szóközök le
    if (!n[0]) { toast("Name can't be empty", WARN); return; }
    home_profile_saved_new();                       // az új profil a mostani kezdőképernyőt kapja
    send(make_cmd(PROF_SAVE_NEW, SLOT_VID, 0, n));
}
void new_click(lv_event_t*) {
    if (c.m->prof_count >= MODEL_MAX_PROFILES) { toast(LV_SYMBOL_WARNING "  All 16 profile slots are used", WARN); return; }
    char d[16]; snprintf(d, sizeof d, "SLOT %d", c.m->prof_count + 1);
    textkb_open("New profile name", d, LINK_PROFILE_NAME - 1, new_done, nullptr);
}
void row_click(lv_event_t* e) { show_detail((int)(intptr_t)lv_event_get_user_data(e)); }

void load_done(bool ok, void*) {
    if (!ok) return;
    send(make_cmd(PROF_LOAD, c.selVid, c.selPid, nullptr)); show_list();
}
void load_click(lv_event_t*) {
    char t[40], m[160]; snprintf(t, sizeof t, "Load \"%s\"?", c.selName);
    int eff = c.sel >= 0 && c.sel < c.m->prof_count ? profile_effective_out(c.m->prof_list[c.sel].out_sel, c.m->global.out_mode) : c.m->slow.out_mode;
    if (eff != c.m->slow.out_mode)
        snprintf(m, sizeof m, "This profile uses %s: AnyTx loads it and restarts to switch the output. Unsaved changes are lost.", out_name(eff));
    else snprintf(m, sizeof m, "Channels, calibration, functions and timers are replaced. Unsaved changes are lost.");
    dialog_confirm(t, m, "Load", ACC, false, load_done, nullptr);
}
void ren_done(bool ok, const char* text, void*) {
    if (!ok) return;
    char n[LINK_PROFILE_NAME]; strncpy(n, text, sizeof n - 1); n[sizeof n - 1] = 0;
    int e = (int)strlen(n); while (e > 0 && n[e - 1] == ' ') n[--e] = 0;
    if (!n[0]) { toast("Name can't be empty", WARN); return; }
    send(make_cmd(PROF_RENAME, c.selVid, c.selPid, n)); strncpy(c.selName, n, sizeof c.selName - 1);
    set_text_if_changed(c.title, n);
}
void ren_click(lv_event_t*) { textkb_open("Rename profile", c.selName, LINK_PROFILE_NAME - 1, ren_done, nullptr); }
void del_done(bool ok, void*) {
    if (!ok) return;
    send(make_cmd(PROF_DELETE, c.selVid, c.selPid, nullptr)); home_profile_deleted(c.selVid, c.selPid); show_list();
}
void del_click(lv_event_t*) {
    char t[40], m[96]; snprintf(t, sizeof t, "Delete \"%s\"?", c.selName);
    snprintf(m, sizeof m, "The saved profile is removed from AnyTx. This can't be undone.");
    dialog_confirm(t, m, "Hold to delete", BAD, true, del_done, nullptr);
}
void back_click(lv_event_t*) {
    if (c.sel >= 0) { show_list(); return; }
    profiles_close(); if (c.onBack) c.onBack();
}
void show_list() { c.sel = -1; vis(c.detail, false); vis(c.list, true); set_title(c.title, "Profiles"); profiles_refresh(); fx_reveal(c.list, FX_BACK); }
void show_detail(int i) {
    if (i < 0 || i >= c.m->prof_count) return;
    const WireProfItem& p = c.m->prof_list[i];
    c.sel = i; c.selVid = p.vid; c.selPid = p.pid; strncpy(c.selName, p.name, LINK_PROFILE_NAME); c.selName[LINK_PROFILE_NAME] = 0;
    vis(c.list, false); vis(c.detail, true); set_text_if_changed(c.title, c.selName); profiles_refresh(); fx_reveal(c.detail, FX_FWD);
}
} // namespace

void profiles_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Profiles", F20, TEXT); lv_obj_set_pos(c.title, 128, 12);
    lv_label_set_long_mode(c.title, LV_LABEL_LONG_DOT); lv_obj_set_width(c.title, 250);

    c.list = make_list(c.page, 50, CONTENT_H - 50);
    lv_obj_t* r = row_card(c.list, "Save changes", "", &c.saveHint); lv_obj_set_width(c.saveHint, 280);
    c.saveBtn = pill_button(r, LV_SYMBOL_SAVE "  Save", 120, ACC); row_right(c.saveBtn); lv_obj_add_event_cb(c.saveBtn, save_click, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.list, "Save as new profile", "Keep it as a separate slot");
    c.newBtn = pill_button(r, LV_SYMBOL_PLUS "  New", 120, ACC); row_right(c.newBtn); lv_obj_add_event_cb(c.newBtn, new_click, LV_EVENT_CLICKED, nullptr);
    for (int i = 0; i < MODEL_MAX_PROFILES; i++) {
        c.row[i] = row_card(c.list, "-", "", &c.rowH[i]); lv_obj_set_width(c.rowH[i], 270);
        c.rowT[i] = lv_obj_get_child(c.row[i], 0);
        c.rowTag[i] = make_label(c.row[i], "", F14, OK); lv_obj_align(c.rowTag[i], LV_ALIGN_RIGHT_MID, -44, 0);
        lv_obj_t* ar = make_label(c.row[i], LV_SYMBOL_RIGHT, F20, MUTED); lv_obj_align(ar, LV_ALIGN_RIGHT_MID, -16, 0);
        make_pressable(c.row[i], SEL);
        lv_obj_add_event_cb(c.row[i], row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    c.empty = row_card(c.list, "No saved profiles yet", "Use \"Save as new profile\" to create one");

    c.detail = make_plain(c.page, 0, 50, SCR_W, CONTENT_H - 50); lv_obj_add_flag(c.detail, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t* dl = make_list(c.detail, 0, CONTENT_H - 50);
    c.dInfo = row_card(dl, "Source", "");
    lv_obj_set_width(lv_obj_get_child(c.dInfo, 1), 400);
    r = row_card(dl, "Load profile", "Replace current setup"); c.loadHint = lv_obj_get_child(r, 1);
    c.loadBtn = pill_button(r, LV_SYMBOL_UPLOAD "  Load", 120, ACC); row_right(c.loadBtn); lv_obj_add_event_cb(c.loadBtn, load_click, LV_EVENT_CLICKED, nullptr);
    r = row_card(dl, "Rename", "Up to 13 characters");
    c.renBtn = pill_button(r, LV_SYMBOL_EDIT "  Rename", 132, 0); row_right(c.renBtn); lv_obj_add_event_cb(c.renBtn, ren_click, LV_EVENT_CLICKED, nullptr);
    r = row_card(dl, "Delete profile", "Remove it from AnyTx");
    c.delBtn = pill_button(r, LV_SYMBOL_TRASH "  Delete", 132, BAD); row_right(c.delBtn); lv_obj_add_event_cb(c.delBtn, del_click, LV_EVENT_CLICKED, nullptr);
}

void profiles_refresh() {
    if (!c.open) return;
    int a = active_index(); const Model& m = *c.m;
    char b[64];
    if (a >= 0) snprintf(b, sizeof b, "Writes into \"%s\"", m.prof_list[a].name); else snprintf(b, sizeof b, "No profile is active");
    set_text_if_changed(c.saveHint, b);
    lv_obj_set_style_opa(c.saveBtn, a >= 0 ? LV_OPA_COVER : LV_OPA_40, 0);
    for (int i = 0; i < MODEL_MAX_PROFILES; i++) {
        bool on = i < m.prof_count; vis(c.row[i], on); if (!on) continue;
        const WireProfItem& p = m.prof_list[i];
        char nm[LINK_PROFILE_NAME + 1]; memcpy(nm, p.name, LINK_PROFILE_NAME); nm[LINK_PROFILE_NAME] = 0;
        set_text_if_changed(c.rowT[i], nm);
        if (p.vid == SLOT_VID) snprintf(b, sizeof b, "Saved slot"); else snprintf(b, sizeof b, "Controller %04X:%04X", p.vid, p.pid);
        if (p.out_sel >= 1 && p.out_sel <= 3) { size_t k = strlen(b); snprintf(b + k, sizeof b - k, "  -  %s", out_name(p.out_sel - 1)); }
        set_text_if_changed(c.rowH[i], b);
        set_text_if_changed(c.rowTag[i], p.active ? LV_SYMBOL_OK "  ACTIVE" : "");
    }
    vis(c.empty, m.prof_count == 0);
    if (c.sel >= 0) {
        if (c.sel >= m.prof_count) { show_list(); return; }
        const WireProfItem& p = m.prof_list[c.sel];
        lv_obj_t* hint = lv_obj_get_child(c.dInfo, 1);
        if (p.vid == SLOT_VID) snprintf(b, sizeof b, "Saved slot%s", p.active ? "  -  active now" : "");
        else snprintf(b, sizeof b, "Controller %04X:%04X%s", p.vid, p.pid, p.active ? "  -  active now" : "");
        if (hint) set_text_if_changed(hint, b);
        int eff = profile_effective_out(p.out_sel, m.global.out_mode);
        char lh[64];
        if (eff != m.slow.out_mode) snprintf(lh, sizeof lh, "Restarts as %s", out_name(eff)); else snprintf(lh, sizeof lh, "Replace current setup");
        set_text_if_changed(c.loadHint, lh);
    }
}
void profiles_open() { c.open = true; vis(c.page, true); c.link->requestProfileList(); show_list(); }
void profiles_close() { if (!c.open) return; c.open = false; c.sel = -1; vis(c.page, false); }
bool profiles_is_open() { return c.open; }

lv_obj_t* profiles_dbg_back() { return c.back; }
lv_obj_t* profiles_dbg_save() { return c.saveBtn; }
lv_obj_t* profiles_dbg_new() { return c.newBtn; }
lv_obj_t* profiles_dbg_row(int i) { return c.row[i]; }
lv_obj_t* profiles_dbg_load() { return c.loadBtn; }
lv_obj_t* profiles_dbg_rename() { return c.renBtn; }
lv_obj_t* profiles_dbg_delete() { return c.delBtn; }
bool      profiles_dbg_in_detail() { return c.sel >= 0; }

} // namespace ui

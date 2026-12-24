#include "profiles.h"
#include "fx.h"
#include "home.h"
#include "model_image.h"
#include "theme.h"
#include "widgets.h"
#include "textkb.h"
#include <stdio.h>
#include <string.h>

namespace ui {

// The library (SD card), two screens:
//   input devices (PROF_DEVICES): level 0 is the list (new device), level 1 one device (load, rename, bind, delete)
//   models (PROF_MODELS): level 1 the models of the loaded device (save, new model), level 2 one model
//   (load, rename, delete)
namespace {
const char* const NEW_RADIO[] = { "Built-in controls", "USB controller", "Copy of the current" };
const char* const TYPE_OPTS[] = { "USB controller", "SBUS input", "PPM input", "ELRS repeater", "Pot/Btn UART" };   // DeviceMode
const char* const NEW_MODEL[] = { "Empty model (defaults)", "Copy of the current model" };

struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr;
    // level 0
    lv_obj_t* type = nullptr; int pendingType = 0; bool rUsb = false;
    lv_obj_t *l0 = nullptr, *newRadio = nullptr, *rRow[LINK_LIB_PAGE] = {}, *rT[LINK_LIB_PAGE] = {}, *rH[LINK_LIB_PAGE] = {}, *rTag[LINK_LIB_PAGE] = {};
    lv_obj_t *rPage = nullptr, *rPageLbl = nullptr, *rPrev = nullptr, *rNext = nullptr, *rEmpty = nullptr;
    // level 1
    lv_obj_t *l1 = nullptr, *loadR = nullptr, *loadRRow = nullptr, *renR = nullptr, *bindR = nullptr, *delR = nullptr, *rInfo = nullptr;
    // list of the models
    lv_obj_t *lm = nullptr, *devInfo = nullptr, *devHint = nullptr, *saveBtn = nullptr, *saveHint = nullptr, *newModel = nullptr, *newModelRow = nullptr, *noDev = nullptr;
    lv_obj_t *mRow[LINK_LIB_PAGE] = {}, *mT[LINK_LIB_PAGE] = {}, *mH[LINK_LIB_PAGE] = {}, *mTag[LINK_LIB_PAGE] = {}, *mPage = nullptr, *mPageLbl = nullptr, *mPrev = nullptr, *mNext = nullptr, *mEmpty = nullptr;
    // level 2
    // small picture of the models' rows (the picture of the home screen)
    lv_obj_t* mImg[LINK_LIB_PAGE] = {}; lv_draw_buf_t* mBuf[LINK_LIB_PAGE] = {}; uint32_t mKey[LINK_LIB_PAGE] = {}, mGen[LINK_LIB_PAGE] = {}; uint32_t gen = 1;
    char mPath[LINK_LIB_PAGE][160] = {};
    lv_obj_t *l2 = nullptr, *loadM = nullptr, *loadMHint = nullptr, *renM = nullptr, *delM = nullptr;
    int level = 0, mode = PROF_MODELS; bool open = false;
    uint16_t radio = 0, model = 0; char rName[LINK_PROFILE_NAME + 1] = {}, mName[LINK_PROFILE_NAME + 1] = {}; uint8_t mOut = 0;
    char mImage[LINK_IMG_NAME] = {}; lv_obj_t *picF = nullptr, *picRow = nullptr, *picImg = nullptr; lv_draw_buf_t* picBuf = nullptr;
} c;

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
void cmd(uint8_t op, uint16_t r, uint16_t m, uint8_t arg = 0, const char* name = nullptr) {
    WireProfCmd w{}; w.op = op; w.radio = r; w.model = m; w.arg = arg; if (name) strncpy(w.name, name, sizeof w.name - 1);
    c.link->profileCmd(w);
}
void list_radios(uint16_t off) { c.link->requestLib(LIB_RADIOS, 0, off); }
void list_models(uint16_t off) { c.link->requestLib(LIB_MODELS, c.radio, off); }
void clean(char* n, const char* t) {
    strncpy(n, t, LINK_PROFILE_NAME - 1); n[LINK_PROFILE_NAME - 1] = 0;
    int e = (int)strlen(n); while (e > 0 && n[e - 1] == ' ') n[--e] = 0;
}
bool active_radio() { return c.m->have_slow && c.m->slow.radio && c.m->slow.radio == c.radio; }

void set_level(int lvl, int dir) {
    c.level = lvl;
    bool dev = c.mode == PROF_DEVICES;
    lv_obj_t* shown = lvl == 0 ? c.l0 : lvl == 1 ? (dev ? c.l1 : c.lm) : c.l2;
    vis(c.l0, shown == c.l0); vis(c.l1, shown == c.l1); vis(c.lm, shown == c.lm); vis(c.l2, shown == c.l2);
    if (lvl == 0) { set_title(c.title, "Input devices"); list_radios(c.m->lib_off[LIB_RADIOS]); }
    if (lvl == 1 && dev) set_title(c.title, c.rName);
    if (lvl == 1 && !dev) { set_title(c.title, "Models"); if (c.radio) list_models(c.m->lib_radio == c.radio ? c.m->lib_off[LIB_MODELS] : 0); }
    if (lvl == 2) set_title(c.title, c.mName);
    fx_reveal(shown, dir > 0 ? FX_FWD : FX_BACK);
    profiles_refresh();
}
void back_click(lv_event_t*) {
    if (c.level > (c.mode == PROF_DEVICES ? 0 : 1)) { set_level(c.level - 1, -1); return; }
    profiles_close(); if (c.onBack) c.onBack();
}

// ── list of the input devices ──
void save_click(lv_event_t*) { cmd(LIB_SAVE, 0, 0); }
void new_radio_kind(int i, void*) {
    static uint8_t kind; kind = (uint8_t)(i == 0 ? 1 : i == 1 ? 0 : 2);     // order of the list: built-in, USB, copy
    textkb_open("New input device name", kind == 1 ? "BUILT-IN" : kind == 0 ? "USB PAD" : "DEVICE", LINK_PROFILE_NAME - 1, [](bool ok, const char* t, void* u) {
        if (!ok) return; char n[LINK_PROFILE_NAME]; clean(n, t); if (!n[0]) { toast("Name can't be empty", WARN); return; }
        if (*(uint8_t*)u) home_profile_saved_new();                       // the USB one is only added: the current one stays loaded
        cmd(LIB_NEW_RADIO, 0, 0, *(uint8_t*)u, n);
    }, &kind);
}
void radio_click(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e); if (i >= c.m->lib_n[LIB_RADIOS]) return;
    const WireLibItem& it = c.m->lib[LIB_RADIOS][i];
    c.rUsb = it.vid != 0xFFF0; c.radio = it.id; memcpy(c.rName, it.name, LINK_PROFILE_NAME); c.rName[LINK_PROFILE_NAME] = 0;
    set_level(1, 1);
}

// ── one input device ──
void load_radio(lv_event_t*) {
    char t[48]; snprintf(t, sizeof t, "Load \"%s\"?", c.rName);
    char b[180]; snprintf(b, sizeof b, c.rUsb && c.m->global.mode ? "Input type is %s: set it to USB controller to use this one. Its last model is loaded too, unsaved changes are lost."
                                       : "Its controls, trim buttons and calibration are loaded, with its last model (Model › Models has its models). Unsaved changes are lost.", input_type_name(c.m->global.mode));
    dialog_confirm(t, b, "Load", ACC, false,
                   [](bool ok, void*) { if (ok) cmd(LIB_LOAD_RADIO, c.radio, 0); }, nullptr);
}
void ren_radio(lv_event_t*) {
    textkb_open("Rename input device", c.rName, LINK_PROFILE_NAME - 1, [](bool ok, const char* t, void*) {
        if (!ok) return; char n[LINK_PROFILE_NAME]; clean(n, t); if (!n[0]) return;
        cmd(LIB_REN_RADIO, c.radio, 0, 0, n); strncpy(c.rName, n, LINK_PROFILE_NAME); set_text_if_changed(c.title, n); }, nullptr);
}
void bind_radio(lv_event_t*) {
    dialog_confirm("Bind to a USB device?", "The USB device plugged in now, or else the next new one, will belong to this input device: it loads by itself when plugged in.", "Bind", ACC, false,
                   [](bool ok, void*) { if (ok) { cmd(LIB_BIND_RADIO, c.radio, 0); toast(LV_SYMBOL_OK "  Binding saved", OK); } }, nullptr);
}
void del_radio(lv_event_t*) {
    char t[48]; snprintf(t, sizeof t, "Delete \"%s\"?", c.rName);
    dialog_confirm(t, "The input device and ALL of its models are removed from the SD card. This can't be undone.", "Hold to delete", BAD, true,
                   [](bool ok, void*) { if (!ok) return; cmd(LIB_DEL_RADIO, c.radio, 0); set_level(0, -1); }, nullptr);
}
void new_model_kind(int i, void*) {
    static uint8_t copy; copy = (uint8_t)i;
    char d[16]; snprintf(d, sizeof d, "MODEL %d", c.m->lib_total[LIB_MODELS] + 1);
    textkb_open("New model name", d, LINK_PROFILE_NAME - 1, [](bool ok, const char* t, void* u) {
        if (!ok) return; char n[LINK_PROFILE_NAME]; clean(n, t); if (!n[0]) { toast("Name can't be empty", WARN); return; }
        if (*(uint8_t*)u) home_profile_saved_new();
        cmd(LIB_NEW_MODEL, c.radio, 0, *(uint8_t*)u, n);
    }, &copy);
}
void new_model(lv_event_t*) {
    if (!active_radio()) { toast(LV_SYMBOL_WARNING "  Load an input device first (System)", WARN); return; }
    choice_sheet_open("New model", NEW_MODEL, 2, 0, new_model_kind, nullptr);
}
// ── the model's picture (Picture): the pictures of the SD images folder, shown by the home screen's Model image widget ──
constexpr int PICK_MAX = 64, PIC = 56;
char g_pick[PICK_MAX][MODEL_IMAGE_NAME]; const char* g_pickOpts[PICK_MAX + 1]; int g_pickN = 0;
void pic_preview() {
    lv_draw_buf_t* old = c.picBuf; c.picBuf = nullptr;
    if (c.mImage[0] && home_image_dir()[0]) { char path[200], err[48]; snprintf(path, sizeof path, "%s/%s", home_image_dir(), c.mImage);
                                             c.picBuf = model_image_load(path, PIC, PIC, err, sizeof err); }
    lv_image_set_src(c.picImg, c.picBuf);
    if (old) { lv_image_cache_drop(old); lv_draw_buf_destroy(old); }
    if (c.picBuf) lv_obj_remove_flag(c.picImg, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(c.picImg, LV_OBJ_FLAG_HIDDEN);
}
void pic_pick(int k, void*) {
    const char* nm = k > 0 && k <= g_pickN ? g_pick[k - 1] : "";
    cmd(LIB_SET_IMAGE, c.radio, c.model, 0, nm);
    snprintf(c.mImage, sizeof c.mImage, "%s", nm);
    pic_preview(); profiles_refresh();
}
// The Picture field: the list comes from the folder read on opening (the model's current picture is in it even if the file is missing)
void build_pic() {
    if (c.picF) { lv_obj_delete(c.picF); c.picF = nullptr; }
    g_pickN = home_image_dir()[0] ? model_image_list(home_image_dir(), g_pick, PICK_MAX) : 0;
    int sel = 0; g_pickOpts[0] = "No picture";
    for (int k = 0; k < g_pickN; k++) { g_pickOpts[k + 1] = g_pick[k]; if (!strcmp(g_pick[k], c.mImage)) sel = k + 1; }
    if (c.mImage[0] && !sel && g_pickN < PICK_MAX) { snprintf(g_pick[g_pickN], MODEL_IMAGE_NAME, "%s", c.mImage); g_pickOpts[g_pickN + 1] = g_pick[g_pickN]; sel = ++g_pickN; }
    c.picF = choice_field_create(c.picRow, "Model picture", g_pickOpts, g_pickN + 1, sel, pic_pick, nullptr);
    lv_obj_set_width(c.picF, 190); row_right(c.picF);
    pic_preview();
}
void model_click(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e); if (i >= c.m->lib_n[LIB_MODELS]) return;
    const WireLibItem& it = c.m->lib[LIB_MODELS][i];
    c.model = it.id; c.mOut = it.out_sel; memcpy(c.mName, it.name, LINK_PROFILE_NAME); c.mName[LINK_PROFILE_NAME] = 0;
    memcpy(c.mImage, it.image, LINK_IMG_NAME); c.mImage[LINK_IMG_NAME - 1] = 0;
    build_pic();
    set_level(2, 1);
}

// ── one model ──
void load_model(lv_event_t*) {
    char t[48], m[160]; snprintf(t, sizeof t, "Load \"%s\"?", c.mName);
    int eff = profile_effective_out(c.mOut, c.m->global.out_mode);
    if (eff != c.m->slow.out_mode) snprintf(m, sizeof m, "This model uses %s: AnyTx loads it and restarts to switch the output. Unsaved changes are lost.", out_name(eff));
    else snprintf(m, sizeof m, "Inputs, mixes, outputs, functions and timers are replaced. Unsaved changes are lost.");
    dialog_confirm(t, m, "Load", ACC, false, [](bool ok, void*) { if (ok) { cmd(LIB_LOAD_MODEL, c.radio, c.model); set_level(1, -1); } }, nullptr);
}
void ren_model(lv_event_t*) {
    textkb_open("Rename model", c.mName, LINK_PROFILE_NAME - 1, [](bool ok, const char* t, void*) {
        if (!ok) return; char n[LINK_PROFILE_NAME]; clean(n, t); if (!n[0]) return;
        cmd(LIB_REN_MODEL, c.radio, c.model, 0, n); strncpy(c.mName, n, LINK_PROFILE_NAME); set_text_if_changed(c.title, n); }, nullptr);
}
void del_model(lv_event_t*) {
    char t[48]; snprintf(t, sizeof t, "Delete \"%s\"?", c.mName);
    dialog_confirm(t, "The model is removed from the SD card. This can't be undone.", "Hold to delete", BAD, true,
                   [](bool ok, void*) { if (!ok) return; cmd(LIB_DEL_MODEL, c.radio, c.model); home_profile_deleted(c.radio, c.model); set_level(1, -1); }, nullptr);
}

// Rows of one page and the pager
void page_row(lv_obj_t* list, lv_obj_t** row, lv_obj_t** lbl, lv_obj_t** prev, lv_obj_t** next, lv_event_cb_t pcb, lv_event_cb_t ncb) {
    *row = row_card(list, "Page", "", lbl);
    *prev = pill_button(*row, LV_SYMBOL_LEFT, 64); lv_obj_align(*prev, LV_ALIGN_RIGHT_MID, -84, 0);
    *next = pill_button(*row, LV_SYMBOL_RIGHT, 64); row_right(*next);
    lv_obj_add_event_cb(*prev, pcb, LV_EVENT_CLICKED, nullptr); lv_obj_add_event_cb(*next, ncb, LV_EVENT_CLICKED, nullptr);
}
void item_rows(lv_obj_t* list, lv_obj_t** row, lv_obj_t** t, lv_obj_t** h, lv_obj_t** tag, lv_event_cb_t cb) {
    for (int i = 0; i < LINK_LIB_PAGE; i++) {
        row[i] = row_card(list, "-", "", &h[i]); lv_obj_set_width(h[i], 270);
        t[i] = lv_obj_get_child(row[i], 0);
        tag[i] = make_label(row[i], "", F14, OK); lv_obj_align(tag[i], LV_ALIGN_RIGHT_MID, -44, 0);
        lv_obj_t* ar = make_label(row[i], LV_SYMBOL_RIGHT, F20, MUTED); lv_obj_align(ar, LV_ALIGN_RIGHT_MID, -16, 0);
        make_pressable(row[i], SEL);
        lv_obj_add_event_cb(row[i], cb, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
}
constexpr int THUMB = 46;
// Picture of the row: only if something else belongs to the model (r, id) than what is shown; the title and subtitle move beside the picture
void row_thumb(int i, uint16_t r, uint16_t id, const char* img) {
    uint32_t key = ((uint32_t)r << 16) | id;
    if (key != c.mKey[i] || c.mGen[i] != c.gen) {
        c.mKey[i] = key; c.mGen[i] = c.gen;
        char path[160] = "";
        bool have = img[0] && home_image_dir()[0];
        if (have) snprintf(path, sizeof path, "%s/%s", home_image_dir(), img);
        if (!have || strcmp(path, c.mPath[i]) || !c.mBuf[i]) {
            lv_draw_buf_t* old = c.mBuf[i]; c.mBuf[i] = nullptr;
            char err[48];
            if (have) c.mBuf[i] = model_image_load(path, THUMB, THUMB, err, sizeof err);
            snprintf(c.mPath[i], sizeof c.mPath[i], "%s", c.mBuf[i] ? path : "");
            lv_image_set_src(c.mImg[i], c.mBuf[i]);
            if (old) { lv_image_cache_drop(old); lv_draw_buf_destroy(old); }
        }
    }
    bool on = c.mBuf[i] != nullptr;
    if (on) lv_obj_remove_flag(c.mImg[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(c.mImg[i], LV_OBJ_FLAG_HIDDEN);
    int x = on ? 18 + THUMB + 12 : 18;
    lv_obj_align(c.mT[i], LV_ALIGN_LEFT_MID, x, -SY(10)); lv_obj_align(c.mH[i], LV_ALIGN_LEFT_MID, x, SY(12));
    lv_obj_set_width(c.mH[i], on ? 270 - THUMB - 12 : 270);
}
// ── Input type: what the sticks come from. The engine can switch only at start-up: it saves and restarts, everything else is kept. ──
void type_confirmed(bool ok, void*) {
    if (!ok) { profiles_refresh(); return; }                     // the picker returns to the actual value
    WireGlobal g = c.m->global; g.mode = (uint8_t)c.pendingType; c.link->setGlobal(g);
    toast(LV_SYMBOL_REFRESH "  Restarting AnyTx", WARN);
}
void type_changed(int i, void*) {
    if (i == c.m->global.mode) return;
    c.pendingType = i; char b[96]; snprintf(b, sizeof b, "AnyTx restarts and reads %s. Your settings and models are kept.", i == 0 ? "the USB controller" : TYPE_OPTS[i]);
    dialog_confirm("Change input type?", b, "Restart", WARN, false, type_confirmed, nullptr);
}
void upname(char* d, const char* s) { int k = 0; for (; s[k] && k < LINK_PROFILE_NAME; k++) d[k] = s[k] >= 'a' && s[k] <= 'z' ? (char)(s[k] - 32) : s[k]; d[k] = 0; }
} // namespace

const char* input_type_name(int mode) { return mode >= 0 && mode < (int)(sizeof TYPE_OPTS / sizeof *TYPE_OPTS) ? TYPE_OPTS[mode] : "?"; }

void profiles_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Input devices", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    lv_label_set_long_mode(c.title, LV_LABEL_LONG_DOT); lv_obj_set_width(c.title, 250);

    // the input devices
    c.l0 = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    lv_obj_t* r = row_card(c.l0, "Input type", "What you steer with");
    c.type = choice_field_create(r, "Input type", TYPE_OPTS, (int)(sizeof TYPE_OPTS / sizeof *TYPE_OPTS), 0, type_changed, nullptr); row_right(c.type);
    r = row_card(c.l0, "New input device", "It need not be plugged in");
    c.newRadio = pill_button(r, LV_SYMBOL_PLUS "  New", 120, ACC); row_right(c.newRadio);
    lv_obj_add_event_cb(c.newRadio, [](lv_event_t*) { choice_sheet_open("New input device", NEW_RADIO, 3, 0, new_radio_kind, nullptr); }, LV_EVENT_CLICKED, nullptr);
    item_rows(c.l0, c.rRow, c.rT, c.rH, c.rTag, radio_click);
    page_row(c.l0, &c.rPage, &c.rPageLbl, &c.rPrev, &c.rNext,
             [](lv_event_t*) { int o = c.m->lib_off[LIB_RADIOS]; if (o >= LINK_LIB_PAGE) list_radios((uint16_t)(o - LINK_LIB_PAGE)); },
             [](lv_event_t*) { int o = c.m->lib_off[LIB_RADIOS] + LINK_LIB_PAGE; if (o < c.m->lib_total[LIB_RADIOS]) list_radios((uint16_t)o); });
    c.rEmpty = row_card(c.l0, "No input devices on the SD card yet", "Add a new one");
    lv_obj_t* n = make_label(c.l0, "An input device is what you fly with: its sticks, pots and buttons (Controls), their calibration and "
                                   "the trim buttons. Each one has its own models (Model > Models).", F14, MUTED);
    lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);

    // one input device
    c.l1 = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.l1, false);
    c.rInfo = row_card(c.l1, "Input device", ""); lv_obj_set_width(lv_obj_get_child(c.rInfo, 1), 400);
    c.loadRRow = row_card(c.l1, "Use this input device", "Loads it with its last model");
    c.loadR = pill_button(c.loadRRow, LV_SYMBOL_UPLOAD "  Load", 120, ACC); row_right(c.loadR); lv_obj_add_event_cb(c.loadR, load_radio, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.l1, "Rename", "Up to 15 characters");
    c.renR = pill_button(r, LV_SYMBOL_EDIT "  Rename", 132, 0); row_right(c.renR); lv_obj_add_event_cb(c.renR, ren_radio, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.l1, "Bind to USB device", "Loads by itself when plugged in");
    c.bindR = pill_button(r, "Bind", 120, 0); row_right(c.bindR); lv_obj_add_event_cb(c.bindR, bind_radio, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.l1, "Delete input device", "With all of its models");
    c.delR = pill_button(r, LV_SYMBOL_TRASH "  Delete", 132, BAD); row_right(c.delR); lv_obj_add_event_cb(c.delR, del_radio, LV_EVENT_CLICKED, nullptr);

    // the models of the loaded input device
    c.lm = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.lm, false);
    c.devInfo = row_card(c.lm, "Input device", "", &c.devHint); lv_obj_set_width(c.devHint, 400);
    lv_obj_set_style_bg_color(c.devInfo, col(SUBROW), 0);
    c.noDev = row_card(c.lm, "No input device loaded", "Pick one: System > Input device > Input devices");
    r = row_card(c.lm, "Save", "", &c.saveHint); lv_obj_set_width(c.saveHint, 280);
    c.saveBtn = pill_button(r, LV_SYMBOL_SAVE "  Save", 120, ACC); row_right(c.saveBtn); lv_obj_add_event_cb(c.saveBtn, save_click, LV_EVENT_CLICKED, nullptr);
    c.newModelRow = row_card(c.lm, "New model", "Empty, or a copy of this one");
    c.newModel = pill_button(c.newModelRow, LV_SYMBOL_PLUS "  New", 120, ACC); row_right(c.newModel); lv_obj_add_event_cb(c.newModel, new_model, LV_EVENT_CLICKED, nullptr);
    item_rows(c.lm, c.mRow, c.mT, c.mH, c.mTag, model_click);
    for (int i = 0; i < LINK_LIB_PAGE; i++) {
        c.mImg[i] = lv_image_create(c.mRow[i]); lv_obj_set_size(c.mImg[i], THUMB, THUMB);
        lv_image_set_inner_align(c.mImg[i], LV_IMAGE_ALIGN_CENTER);
        lv_obj_align(c.mImg[i], LV_ALIGN_LEFT_MID, 14, 0); lv_obj_remove_flag(c.mImg[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(c.mImg[i], LV_OBJ_FLAG_HIDDEN);
    }
    page_row(c.lm, &c.mPage, &c.mPageLbl, &c.mPrev, &c.mNext,
             [](lv_event_t*) { int o = c.m->lib_off[LIB_MODELS]; if (o >= LINK_LIB_PAGE) list_models((uint16_t)(o - LINK_LIB_PAGE)); },
             [](lv_event_t*) { int o = c.m->lib_off[LIB_MODELS] + LINK_LIB_PAGE; if (o < c.m->lib_total[LIB_MODELS]) list_models((uint16_t)o); });
    c.mEmpty = row_card(c.lm, "No models yet", "Save, or add a new model");

    c.l2 = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.l2, false);
    r = row_card(c.l2, "Load model", "Replace the current model", &c.loadMHint);
    c.loadM = pill_button(r, LV_SYMBOL_UPLOAD "  Load", 120, ACC); row_right(c.loadM); lv_obj_add_event_cb(c.loadM, load_model, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.l2, "Rename", "Up to 15 characters");
    c.renM = pill_button(r, LV_SYMBOL_EDIT "  Rename", 132, 0); row_right(c.renM); lv_obj_add_event_cb(c.renM, ren_model, LV_EVENT_CLICKED, nullptr);
    c.picRow = row_card(c.l2, "Picture", "On the home screen");
    lv_obj_set_height(c.picRow, SY(76));
    c.picImg = lv_image_create(c.picRow); lv_obj_set_size(c.picImg, PIC, PIC); lv_image_set_inner_align(c.picImg, LV_IMAGE_ALIGN_CENTER);
    lv_obj_align(c.picImg, LV_ALIGN_RIGHT_MID, -214, 0); lv_obj_remove_flag(c.picImg, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(c.picImg, LV_OBJ_FLAG_HIDDEN);
    r = row_card(c.l2, "Delete model", "Remove it from the SD card");
    c.delM = pill_button(r, LV_SYMBOL_TRASH "  Delete", 132, BAD); row_right(c.delM); lv_obj_add_event_cb(c.delM, del_model, LV_EVENT_CLICKED, nullptr);
}

namespace {
// The screen of the models follows the loaded input device (USB plug-in, loading in System)
void follow_active() {
    uint16_t r = c.m->have_slow ? c.m->slow.radio : 0;
    if (r == c.radio) return;
    c.radio = r; memcpy(c.rName, c.m->slow.radio_name, LINK_PROFILE_NAME); c.rName[LINK_PROFILE_NAME] = 0;
    if (c.level == 2) set_level(1, -1); else if (r) list_models(0);
}
} // namespace

void profiles_refresh() {
    if (!c.open) return;
    const Model& m = *c.m; char b[80], nm[LINK_PROFILE_NAME + 1];
    if (c.mode == PROF_MODELS) follow_active();
    if (c.level == 0) {
        if (!choice_field_busy(c.type)) choice_field_set(c.type, m.global.mode < sizeof TYPE_OPTS / sizeof *TYPE_OPTS ? m.global.mode : 0);
        int n = m.lib_n[LIB_RADIOS];
        for (int i = 0; i < LINK_LIB_PAGE; i++) {
            bool on = i < n; vis(c.rRow[i], on); if (!on) continue;
            const WireLibItem& it = m.lib[LIB_RADIOS][i];
            upname(nm, it.name); set_text_if_changed(c.rT[i], nm);
            if (it.vid == 0xFFF0) snprintf(b, sizeof b, "Built-in / manual controls"); else if (it.vid == 0xFFF1) snprintf(b, sizeof b, "USB  -  waits for its device"); else snprintf(b, sizeof b, "USB device %04X:%04X", it.vid, it.pid);
            set_text_if_changed(c.rH[i], b);
            set_text_if_changed(c.rTag[i], it.active ? LV_SYMBOL_OK "  ACTIVE" : "");
        }
        int tot = m.lib_total[LIB_RADIOS], off = m.lib_off[LIB_RADIOS];
        vis(c.rPage, tot > LINK_LIB_PAGE);
        snprintf(b, sizeof b, "%d-%d of %d", tot ? off + 1 : 0, off + n, tot); set_text_if_changed(c.rPageLbl, b);
        vis(c.rEmpty, m.lib_have[LIB_RADIOS] && tot == 0);
        return;
    }
    if (c.level == 1 && c.mode == PROF_DEVICES) {
        bool act = active_radio();
        vis(c.loadRRow, !act);
        lv_obj_t* hint = lv_obj_get_child(c.rInfo, 1);
        snprintf(b, sizeof b, "%s%s", c.rName, act ? "  -  in use now" : ""); if (hint) set_text_if_changed(hint, b);
        return;
    }
    if (c.level == 1) {
        bool have = c.radio != 0;
        vis(c.devInfo, have); vis(c.noDev, !have); vis(c.newModelRow, have);
        upname(nm, c.rName); snprintf(b, sizeof b, "%s  -  change it in System > Input device", nm); set_text_if_changed(c.devHint, b);
        if (have && m.slow.model) snprintf(b, sizeof b, "Into %s / %s", m.slow.radio_name, m.slow.prof_name);
        else if (have) snprintf(b, sizeof b, "As a new model of %s", m.slow.radio_name);
        else snprintf(b, sizeof b, "Creates an input device and a model");
        set_text_if_changed(c.saveHint, b);
        bool mine = have && m.lib_radio == c.radio;
        int n = mine ? m.lib_n[LIB_MODELS] : 0;
        for (int i = 0; i < LINK_LIB_PAGE; i++) {
            bool on = i < n; vis(c.mRow[i], on); if (!on) continue;
            const WireLibItem& it = m.lib[LIB_MODELS][i];
            upname(nm, it.name); set_text_if_changed(c.mT[i], nm);
            row_thumb(i, c.radio, it.id, it.image);
            if (it.out_sel >= 1 && it.out_sel <= 3) snprintf(b, sizeof b, "Output: %s", out_name(it.out_sel - 1)); else snprintf(b, sizeof b, "Device default output");
            set_text_if_changed(c.mH[i], b);
            set_text_if_changed(c.mTag[i], it.active ? LV_SYMBOL_OK "  ACTIVE" : "");
        }
        int tot = mine ? m.lib_total[LIB_MODELS] : 0, off = m.lib_off[LIB_MODELS];
        vis(c.mPage, tot > LINK_LIB_PAGE);
        snprintf(b, sizeof b, "%d-%d of %d", tot ? off + 1 : 0, off + n, tot); set_text_if_changed(c.mPageLbl, b);
        vis(c.mEmpty, mine && m.lib_have[LIB_MODELS] && tot == 0);
        return;
    }
    int eff = profile_effective_out(c.mOut, m.global.out_mode);
    if (eff != m.slow.out_mode) snprintf(b, sizeof b, "Restarts as %s", out_name(eff)); else snprintf(b, sizeof b, "Replace the current model");
    set_text_if_changed(c.loadMHint, b);
}
// The library changed (EV_PROFILE): requesting the visible page again
void profiles_library_changed() {
    if (!c.open) return;
    c.gen++;
    if (c.level == 0) list_radios(c.m->lib_off[LIB_RADIOS]);
    else if (c.radio && !(c.mode == PROF_DEVICES && c.level == 1)) list_models(c.m->lib_radio == c.radio ? c.m->lib_off[LIB_MODELS] : 0);
}
void profiles_open(int mode) {
    c.open = true; c.mode = mode; vis(c.page, true); c.gen++;
    if (mode == PROF_DEVICES) { c.m->lib_off[LIB_RADIOS] = 0; set_level(0, 1); return; }
    c.radio = c.m->have_slow ? c.m->slow.radio : 0;                   // the models: always those of the loaded input device
    memcpy(c.rName, c.m->slow.radio_name, LINK_PROFILE_NAME); c.rName[LINK_PROFILE_NAME] = 0;
    c.m->lib_off[LIB_MODELS] = 0; set_level(1, 1);
}
void profiles_close() { if (!c.open) return; c.open = false; c.level = 0; vis(c.page, false); }
bool profiles_is_open() { return c.open; }
// In every frame: the screen of the models should follow the loaded input device (save, load, USB plug-in)
void profiles_update() {
    if (!c.open || c.mode != PROF_MODELS) return;
    uint16_t r = c.m->have_slow ? c.m->slow.radio : 0;
    if (r != c.radio || (r && strncmp(c.rName, c.m->slow.radio_name, LINK_PROFILE_NAME))) {
        if (r == c.radio) { memcpy(c.rName, c.m->slow.radio_name, LINK_PROFILE_NAME); c.rName[LINK_PROFILE_NAME] = 0; }
        profiles_refresh();
    }
}

lv_obj_t* profiles_dbg_back() { return c.back; }
lv_obj_t* profiles_dbg_save() { return c.saveBtn; }
lv_obj_t* profiles_dbg_new_radio() { return c.newRadio; }
lv_obj_t* profiles_dbg_new_model() { return c.newModel; }
lv_obj_t* profiles_dbg_radio(int i) { return i >= 0 && i < LINK_LIB_PAGE ? c.rRow[i] : nullptr; }
lv_obj_t* profiles_dbg_model(int i) { return i >= 0 && i < LINK_LIB_PAGE ? c.mRow[i] : nullptr; }
lv_obj_t* profiles_dbg_load_radio() { return c.loadR; }
lv_obj_t* profiles_dbg_load_model() { return c.loadM; }
lv_obj_t* profiles_dbg_rename_model() { return c.renM; }
lv_obj_t* profiles_dbg_delete_model() { return c.delM; }
lv_obj_t* profiles_dbg_delete_radio() { return c.delR; }
lv_obj_t* profiles_dbg_next(int lvl) { return lvl ? c.mNext : c.rNext; }
int       profiles_dbg_level() { return c.level; }
int       profiles_dbg_mode() { return c.mode; }
lv_obj_t* profiles_dbg_picture() { return c.picF; }
const char* profiles_dbg_picture_name() { return c.mImage; }
lv_obj_t* profiles_dbg_thumb(int i) { return i >= 0 && i < LINK_LIB_PAGE && c.mBuf[i] && !lv_obj_has_flag(c.mImg[i], LV_OBJ_FLAG_HIDDEN) ? c.mImg[i] : nullptr; }
lv_obj_t* profiles_dbg_device_info() { return c.devHint; }

} // namespace ui

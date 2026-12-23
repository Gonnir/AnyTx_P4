#pragma once
// Moving the SD card between the two boards: the library, the layouts and the pictures written by one board have to load unchanged on the other.
//   ui_sim xsave            a fresh card: a model with every kind of field filled, saved; its state goes to xchg.bin
//   ui_sim xload            anytx_sim_fs + xchg.bin of the other board: loads, compares, then edits and saves the model, new xchg.bin
//   ui_sim xcheck           loads and compares only (the way back)
// Included by ui_sim.cpp (uses its helpers). The runs are chained by run_tests.sh.
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
typedef std::map<std::string, std::string> Blobs;

// Files of the card that carry the models (settings.bin belongs to the board, the engine may rewrite it)
static Blobs xchg_files() {
    Blobs m; namespace fs = std::filesystem;
    for (const char* d : { "anytx_sim_fs/r", "anytx_sim_fs/home", "anytx_sim_fs/images" }) {
        if (!fs::exists(d)) continue;
        for (auto& e : fs::recursive_directory_iterator(d)) if (e.is_regular_file()) {
            std::ifstream f(e.path(), std::ios::binary); m[e.path().generic_string()] = std::string(std::istreambuf_iterator<char>(f), {});
        }
    }
    return m;
}
#define XB(x) std::string((const char*)&(x), sizeof(x))
// What the user has on the display: the model and the radio as they came over the link, and the layout
static Blobs xchg_state() {
    Blobs s; auto arr = [&](const char* n, const auto& a) { int i = 0; for (auto& e : a) { char k[32]; snprintf(k, sizeof k, "%s[%02d]", n, i++); s[k] = XB(e); } };
    arr("input name", model.in_name); arr("input line", model.expo); arr("mix line", model.mixl); arr("output", model.out); arr("curve", model.curve);
    arr("gvar", model.gv); arr("logic", model.ls); arr("telemetry alarm", model.talarm); arr("special function", model.sf); arr("timer", model.tm);
    arr("control", model.ctl); arr("calibration", model.cal);
    s["trims"] = XB(model.trims); s["trim buttons"] = XB(model.tbtn); s["model settings"] = XB(model.prof);
    s["ids"] = XB(model.slow.radio) + XB(model.slow.model); s["radio name"] = model.slow.radio_name; s["model name"] = model.slow.prof_name; s["picture"] = model.slow.model_img;
    const HomeLayout& L = *ui::home_layout();
    s["layout: pages"] = XB(L.pages); s["layout: widgets"] = XB(L.w); s["layout: counts"] = XB(L.wcount); s["layout: starts"] = XB(L.wstart); s["layout: toggle"] = XB(L.virt_toggle);
    s["layout: button names"] = XB(L.virt_name); s["layout: axis kinds"] = XB(L.vax_kind); s["layout: axis values"] = XB(L.vax_value); s["layout: axis names"] = XB(L.vax_name);
    s["layout: pictures"] = XB(L.img_name); s["layout: sensors"] = XB(L.tsens); s["layout: sticks"] = XB(L.wcfg);
    // the channels with the same stick positions; CH16 hangs on a pin that only the P4 has
    std::string ch; for (int i = 0; i < 15; i++) ch += XB(model.fast.ch[i]);
    s["channels"] = ch;
    return s;
}
static void xchg_write(const Blobs& b) {
    FILE* f = fopen("xchg.bin", "wb"); CHECK(f); if (!f) return;
    for (auto& e : b) { uint32_t n[2] = { (uint32_t)e.first.size(), (uint32_t)e.second.size() }; fwrite(n, 4, 2, f); fwrite(e.first.data(), 1, n[0], f); fwrite(e.second.data(), 1, n[1], f); }
    fclose(f);
}
static Blobs xchg_read() {
    Blobs b; FILE* f = fopen("xchg.bin", "rb"); if (!f) return b;
    uint32_t n[2]; while (fread(n, 4, 2, f) == 2) { std::string k(n[0], 0), v(n[1], 0); if (fread(&k[0], 1, n[0], f) != n[0] || fread(&v[0], 1, n[1], f) != n[1]) break; b[k] = v; }
    fclose(f); return b;
}
static void xchg_same(const char* what, const Blobs& want, const Blobs& got) {
    int bad = 0;
    for (auto& e : want) { auto it = got.find(e.first); if (it == got.end() || it->second != e.second) { bad++; printf("    DIFFERENT %s: %s\n", what, e.first.c_str()); } }
    for (auto& e : got) if (!want.count(e.first)) { bad++; printf("    NEW %s: %s\n", what, e.first.c_str()); }
    printf("    %s: %d items, %d different\n", what, (int)want.size(), bad); CHECK(!want.empty() && bad == 0);
}
static void xchg_sticks() {
    sim_pad_axis(0, 16000); sim_pad_axis(1, -24000); sim_pad_axis(2, 9000); sim_pad_axis(3, -32767); step(600);     // throttle down: the lock opens
    sim_pad_axis(3, -12000); step(3000);
}
// Every page of the layout is built on this board, all widgets with their own type, nothing is cut off (more units than a page: it scrolls)
static void xchg_pages(const char* tag) {
    ui::goto_tab(ui::TAB_HOME); step(300); const HomeLayout& L = *ui::home_layout();
    CHECK(ui::home_dbg_pages() == L.pages);
    for (int p = 0; p < L.pages; p++) {
        ui::home_dbg_goto(p); step(500);
        int units = home_page_units(L, p, 4), over = ui::home_dbg_overflow(p); printf("    page %d: %d / %d units, overflow %d px\n", p + 1, units, HOME_PAGE_UNITS, over);
        CHECK((units > HOME_PAGE_UNITS) == (over > 0));
        for (int i = 0; i < home_page_widgets(L, p); i++) CHECK(ui::home_dbg_widget_type(p, i) == L.w[p][i]);
        char n[32]; snprintf(n, sizeof n, "X%s_page%d", tag, p + 1); snap(n);
    }
    ui::home_dbg_goto(0); step(300);
}

// A model in which every kind of field differs from its default
static void xchg_fill() {
    auto name = [](char* d, int n, const char* f, int i) { char b[24]; snprintf(b, sizeof b, f, i); io_set_name(d, n, b); };
    for (int i = 0; i < CURVE_MAX; i++) {
        WireCurve c{}; c.type = i & 1; c.smooth = (i >> 1) & 1; c.points = (uint8_t)(2 + i); name(c.name, CURVE_NAME, "c%d", i + 1);
        for (int k = 0; k < c.points; k++) c.y[k] = (int8_t)(-90 + k * 180 / (c.points - 1) + (k & 1) * 5);
        for (int k = 0; c.type && k < c.points - 2; k++) c.x[k] = (int8_t)(-95 + (k + 1) * 180 / (c.points - 1));
        CHECK(curve_valid(c)); cl->setCurve((uint8_t)i, c);
    }
    for (int i = 0; i < GVAR_MAX; i++) { WireGVar g{}; name(g.name, CURVE_NAME, "g%d", i + 1); g.min = (int16_t)(-100 - i); g.max = (int16_t)(500 + i); g.value = (int16_t)(20 + 7 * i); g.prec = i & 1; g.popup = (i >> 1) & 1; CHECK(gvar_valid(g)); cl->setGVar((uint8_t)i, g); }
    { WireTrims t{}; for (int i = 0; i < TRIM_MAX; i++) t.v[i] = (int8_t)(i * 5 - 17); t.step = 3; cl->setTrims(t); }
    { WireTrimBtns b = trimbtns_default(); b.up[0] = 4; b.dn[0] = 5; b.up[1] = TRIM_BTN_VIRT0 + 14; b.dn[1] = TRIM_BTN_VIRT0 + 15; b.up[2] = TRIM_BTN_PANEL0; b.dn[2] = TRIM_BTN_PANEL0 + 3; CHECK(trimbtns_valid(b)); cl->setTrimBtns(b); }
    step(300);
    for (int i = 0; i < NUM_INPUTS; i++) { WireName n{}; name(n.name, IO_NAME, "In%d", i + 1); cl->setInputName((uint8_t)i, n); }
    for (int i = 0; i < EXPO_MAX; i++) {                         // all 64 lines: 4 for each input, the first one without a switch decides
        WireExpo e{}; int in = i / 4, k = i % 4; e.chn = (uint8_t)in; e.src_type = LSO_AXIS; e.src_idx = (uint8_t)(in & 7); e.weight = (int16_t)(100 - in * 3 - k); e.offset = (int16_t)(k * 2 - in);
        if (k < 3) { e.sw_type = k == 1 ? LSO_VIRT : LSO_BUTTON; e.sw_idx = (uint8_t)(8 + (in & 7)); e.flags = k == 2 ? EXPO_SW_INV : 0; if (k == 2) { e.sw_type = LSO_LOGIC; e.sw_idx = LS_MAX - 1; e.flags = 0; } }
        e.trim = (uint8_t)(in % 9); e.curve.type = (uint8_t)(in % 4);
        e.curve.value = (int8_t)(e.curve.type == CURVE_FUNC ? 1 + k : e.curve.type == CURVE_CUSTOM ? (k & 1 ? -(in + 1) : in + 1) : 10 * k - 15);
        if (in == 5 && k == 3) e.weight = GV_REF + 3;
        if (in == 2) { e.src_idx = 3; e.weight = 100; e.offset = 0; e.trim = 0; e.curve = { CURVE_DIFF, 0 }; }            // I3: a clean throttle (the lock has to open)
        CHECK(expo_valid(e)); cl->setExpo((uint8_t)i, e);
    }
    step(400);
    for (int i = 0; i < MIXL_MAX; i++) {                         // all 64 lines: 4 for each channel
        WireMixLine m{}; int ch = i / 4, k = i % 4; m.dest = (uint8_t)ch; m.src_type = LSO_INPUT; m.src_idx = (uint8_t)((ch + k * 3) & 15); m.weight = (int16_t)(k ? 20 - k * 9 : 100); m.offset = (int16_t)(k * 3);
        m.curve.type = (uint8_t)((ch + k) % 4); m.curve.value = (int8_t)(m.curve.type == CURVE_FUNC ? FN_ABS_X : m.curve.type == CURVE_CUSTOM ? -(1 + ch) : 12);
        if (k == 1) { m.src_type = LSO_VAXIS; m.src_idx = (uint8_t)(ch & 7); m.mltpx = ch & 1 ? MLTPX_MUL : MLTPX_ADD; m.weight = 60; }
        if (k == 2) { m.src_type = ch & 1 ? LSO_TRIM : LSO_GVAR; m.src_idx = (uint8_t)(ch & 7); m.weight = -(GV_REF + 2); }
        if (k == 3) { m.sw_type = LSO_LOGIC; m.sw_idx = (uint8_t)(ch % LS_MAX); m.flags = MIXL_SW_INV | MIXL_NO_TRIM; m.mltpx = MLTPX_REPL; m.delay_up = 3; m.delay_dn = 2; m.slow_up = 5; m.slow_dn = 4; }
        if (ch == 2) { m = WireMixLine{}; if (!k) m = mixline(2, LSO_INPUT, 2); }
        if (ch == 15) { m = WireMixLine{}; if (!k) m = mixline(15, LSO_PAXIS, 0); }           // the P4's IO28; there is no such pin on the S3
        CHECK(mixl_valid(m)); cl->setMixLine((uint8_t)i, m);
    }
    step(400);
    for (int i = 0; i < NUM_OUTPUTS; i++) { WireOutput o = output_default(); name(o.name, IO_NAME, "Out%d", i + 1); if (i != 2) { o.flags = i & 1; o.min = (int8_t)(-100 + i); o.max = (int8_t)(99 - i); o.subtrim = (int16_t)(i * 13 - 90); o.curve = (int8_t)(i & 4 ? -(i + 1) : 0); }
        o.fs_mode = i & 1; o.fs_value = (int8_t)(i * 6 - 50); CHECK(output_valid(o)); cl->setOutput((uint8_t)i, o); }
    for (int i = 0; i < LS_MAX; i++) { WireLogic l{}; l.func = (uint8_t)(i & 1 ? LS_A_LT_X : LS_A_GT_X); l.a_type = LSO_AXIS; l.a_idx = (uint8_t)(i & 3); l.x = i & 2 ? -20 : 10; l.and_type = LSO_VIRT; l.and_idx = (uint8_t)(i & 15); l.neg = i & 1 ? LS_NEG_AND : 0; l.delay = (uint8_t)i; l.duration = 0; cl->setLogic((uint8_t)i, l); }
    for (int i = 0; i < TELEM_MAX_ALARMS; i++) { WireTAlarm a{}; a.sensor = (uint8_t)(1 + i); while (a.sensor < TS_COUNT && !TELEM_SENSORS[a.sensor].numeric) a.sensor++; a.above = i & 1; a.track = (uint16_t)(100 + i); a.value = TELEM_SENSORS[a.sensor].lo + 1; CHECK(talarm_valid(a)); cl->setTAlarm((uint8_t)i, a); }
    for (int i = 0; i < LINK_MAX_TIMERS; i++) cl->setTimer((uint8_t)i, WireTimer{ 1, (uint8_t)(i & 1), (uint16_t)(60 + 30 * i), (uint8_t)(i == 1) });
    { WireSF f = model.sf[0]; f.type = 1; f.trig_type = LSO_VIRT; f.trig_index = 13; f.fire_active = 1; f.sound_track = 217; cl->setSF(0, f); f.trig_index = 12; f.sound_track = 220; cl->setSF(LINK_MAX_SF - 1, f); }
    for (int i = 0; i < CTL_MAX; i++) { WireControl c{}; name(c.name, CTL_NAME, "Sw%d", i + 1); c.type = i < 8 ? LSO_AXIS : LSO_BUTTON; c.idx = (uint8_t)(i < 8 ? i : i - 8); c.trim = (uint8_t)(i < 8 ? i + 1 : 0); CHECK(control_valid(c)); cl->setControl((uint8_t)i, c); }
    { WireProfileMeta p = model.prof; p.model_id = 42; p.trim_sound_off = 0x00A5; p.panel_io = 1; cl->setProfileMeta(p); }
    step(800);
}
static void xchg_layout(HomeLayout& L) {
    static const uint8_t P[HOME_MAX_PAGES][HOME_MAX_WIDGETS] = {
        { HW_GIMBALS, HW_TIMER, HW_LINK, HW_CH5_12 },                              // the P4's full page: 7 units, scrolls on the S3
        { HW_CLASSIC, HW_IMAGE },
        { HW_VIRT_1U, HW_VIRT_4U, HW_MODEL, HW_TELEM },
        { HW_VAX1, HW_VAX1 + 1, HW_VAX1 + 2, HW_VAX1 + 3, HW_VAX1 + 4, HW_VAX1 + 5, HW_VAX1 + 6, HW_VAX8 },
        { HW_TIMER_SLIM, HW_TIMER_HUGE, HW_TIMERS, HW_LINK_BAR, HW_TRIMS, HW_CH1_8, HW_CH9_16 },
        { HW_STICK, HW_GPS, HW_CH_ALL, HW_VIRT_2U, HW_VIRT_3U } };
    L = HomeLayout{}; L.pages = HOME_MAX_PAGES; memcpy(L.w, P, sizeof L.w);
    L.wcount[5][3] = 6; L.wcount[5][4] = 8; L.wstart[5][4] = 5; L.wcount[2][0] = 8; L.wcount[2][1] = 4; L.wstart[2][1] = 9; L.wstart[2][3] = 1; L.tsens[2][3][0] = 2; L.tsens[2][3][1] = 3; L.virt_toggle = 0x0F0A;
    for (int i = 0; i < 8; i++) { L.wcfg[0][0][i] = (uint8_t)(i + 1); L.wcfg[5][0][i] = (uint8_t)(i == 2 ? HCFG_TRIM_NONE : 8 - i); } L.wcfg[1][0][1] = 3 | HCFG_INV;
    for (int i = 0; i < HOME_VIRT_MAX; i++) snprintf(L.virt_name[i], HOME_VIRT_NAME, "Btn %d", i + 1);
    for (int i = 0; i < HOME_VAX_MAX; i++) { L.vax_kind[i] = (uint8_t)(i % VAX_KIND_COUNT); L.vax_value[i] = (int8_t)(L.vax_kind[i] == VAX_SPRING ? 0 : L.vax_kind[i] == VAX_SW6 ? vax_sw6_value(i % 6) : i * 9 - 30); snprintf(L.vax_name[i], HOME_VIRT_NAME, "Ax %d", i + 1); }
    HomeLayout before = L; home_sanitize(L); CHECK(!memcmp(&before, &L, sizeof L));                                 // everything in it is valid
    ui::home_rebuild();
}

static int xchg_run(const char* mode, HomeStore& store) {
    const bool save = !strcmp(mode, "xsave"), edit = !strcmp(mode, "xload"); const char* tag = save ? "1" : edit ? "2" : "3";
    if (save) {
        printf("[xchg] saving on this board\n");
        sim_pad_plug(true); step(400);
        { FILE* f = fopen("anytx_sim_fs/images/plane.png", "wb"); CHECK(f); if (f) { fwrite(TEST_PNG, 1, sizeof TEST_PNG, f); fclose(f); } }
        lib_cmd(LIB_SAVE, 0, 0); step(1500); CHECK(model.slow.radio && model.slow.model);
        xchg_fill(); lib_cmd(LIB_SET_IMAGE, model.slow.radio, model.slow.model, 0, "plane.png"); step(500);
        xchg_layout(store.layout()); store.changed(true, ms_now()); step(1500);
        lib_cmd(LIB_SAVE, 0, 0); step(1500);
        lib_cmd(LIB_REN_MODEL, model.slow.radio, model.slow.model, 0, "TRAVELLER"); step(1500);
        Blobs before = xchg_files(); xchg_sticks(); xchg_pages(tag); xchg_write(xchg_state()); xchg_same("files while in use", before, xchg_files());
    } else {
        Blobs want = xchg_read(), files = xchg_files();
        printf("[xchg] a card from the other board: %d files\n", (int)files.size());
        sim_pad_plug(true); step(2500); xchg_sticks(); step(500);
        printf("    '%s' / '%s', picture '%s'\n", model.slow.radio_name, model.slow.prof_name, model.slow.model_img);
        xchg_same("state", want, xchg_state());
        xchg_pages(tag);
        { int w = 0, h = 0; const char* e = ""; ui::home_dbg_goto(1); step(500); CHECK(ui::home_dbg_image(&w, &h, &e) && w > 0 && h > 0); printf("    picture %dx%d %s\n", w, h, e); }
        xchg_same("files after loading", files, xchg_files());          // merely loading rewrites nothing
        printf("    CH16 (IO28 pot, P4 only): %d%%\n", model.chPercent(15));
        if (edit) {                                                     // the other board changes it and saves, then the card goes back
            WireOutput o = model.out[0]; io_set_name(o.name, IO_NAME, "Edit"); o.max = 60; cl->setOutput(0, o);
            WireMixLine m = model.mixl[20]; m.weight = -77; cl->setMixLine(20, m);
            HomeLayout& L = store.layout(); home_widget_swap(L, 0, 0, 2); snprintf(L.virt_name[3], HOME_VIRT_NAME, "Edited"); store.changed(true, ms_now()); ui::home_rebuild(); step(1500);
            lib_cmd(LIB_SAVE, 0, 0); step(2000); xchg_sticks(); xchg_write(xchg_state());
            Blobs now = xchg_files(); int ch = 0; for (auto& e : files) ch += now[e.first] != e.second; CHECK(now.size() == files.size() && ch == 2);      // the model and its layout
        }
    }
    printf("\n%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}

// Sanitising the home screen layout (app/home_layout.h): bad file, holes, invalid values.
#include "../src/app/home_layout.h"
#include "../src/app/home_store.h"
#include <stdlib.h>
#include <stdio.h>

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main() {
    HomeLayout d; home_sanitize(d);
    CHECK(d.pages == 1); CHECK(home_page_widgets(d, 0) == 4); CHECK(d.w[0][0] == HW_GIMBALS); CHECK(home_virt_used(d) == 0);

    HomeLayout bad; bad.magic = 0x12; bad.pages = 5; home_sanitize(bad);       // unknown file: defaults
    CHECK(bad.pages == 1 && bad.w[0][0] == HW_GIMBALS);

    HomeLayout l; l.pages = 9; l.w[0][1] = 0; l.w[0][2] = 200; l.w[1][3] = HW_VIRT; l.wcount[1][3] = 5; l.w[5][0] = HW_MODEL;
    l.virt_name[2][0] = 'A'; l.virt_name[2][1] = (char)0x07; l.virt_name[3][HOME_VIRT_NAME - 1] = 'x';
    home_sanitize(l);
    CHECK(l.pages == HOME_MAX_PAGES);
    CHECK(home_page_widgets(l, 0) == 2 && l.w[0][0] == HW_GIMBALS && l.w[0][1] == HW_CH5_12);
    CHECK(home_page_widgets(l, 1) == 1 && l.w[1][0] == HW_VIRT_1U && l.wcount[1][0] == HOME_DEF_VIRT_COUNT);   // compacted, invalid count -> 4
    CHECK(l.virt_name[2][1] == '?'); CHECK(l.virt_name[3][HOME_VIRT_NAME - 1] == 0);

    // numbering: 4 big, 8 small below (continued), 6 on the next page (cut to 4 at the end of 16), then one from a fixed Virt 3
    HomeLayout v; v.pages = 2;
    v.w[0][0] = HW_VIRT_BIG; v.wcount[0][0] = 4; v.w[0][1] = HW_VIRT; v.wcount[0][1] = 8;
    v.w[1][0] = HW_VIRT; v.wcount[1][0] = 6; v.w[1][1] = HW_VIRT_BIG; v.wcount[1][1] = 2; v.wstart[1][1] = 3; v.w[1][2] = HW_VIRT; v.wcount[1][2] = 2;
    home_sanitize(v); int f, c;
    home_virt_range(v, 0, 0, &f, &c); CHECK(f == 0 && c == 4);
    home_virt_range(v, 0, 1, &f, &c); CHECK(f == 4 && c == 8);
    home_virt_range(v, 1, 0, &f, &c); CHECK(f == 12 && c == 4);
    home_virt_range(v, 1, 1, &f, &c); CHECK(f == 2 && c == 2);
    home_virt_range(v, 1, 2, &f, &c); CHECK(f == 4 && c == 2);       // continues from there after the fixed one
    CHECK(home_virt_used(v) == 0xFFFF);

    // old (v2) file: the button widgets run from Virt 1 to the old common count
    HomeLayoutV2 o; memset(&o, 0, sizeof o); o.magic = 0xA7; o.version = 2; o.pages = 2; o.w[0][0] = HW_GIMBALS; o.w[1][0] = HW_VIRT; o.w[1][1] = HW_VIRT_BIG;
    o.virt_count = 6; o.virt_toggle = 0x05; strcpy(o.virt_name[1], "GEAR"); o.vax_kind[2] = VAX_SW6; o.vax_value[2] = 60;
    HomeLayout m; CHECK(home_from_bytes((const uint8_t*)&o, sizeof o, m));
    CHECK(m.version == 3 && m.pages == 2 && m.w[1][0] == HW_VIRT_2U && m.w[1][1] == HW_VIRT_4U && m.wcount[1][0] == 6 && m.wstart[1][1] == 1 && m.virt_toggle == 0x05);
    CHECK(strcmp(m.virt_name[1], "GEAR") == 0 && m.vax_kind[2] == VAX_SW6 && m.vax_value[2] == 60);
    home_virt_range(m, 1, 1, &f, &c); CHECK(f == 0 && c == 6);
    HomeLayout m1; CHECK(home_from_bytes((const uint8_t*)&o, HOME_V1_SIZE, m1)); CHECK(m1.vax_kind[2] == VAX_SLIDER && m1.wcount[1][0] == 6);
    HomeLayout cur; CHECK(home_from_bytes((const uint8_t*)&v, sizeof v, cur)); CHECK(cur.wcount[0][1] == 8);
    CHECK(!home_from_bytes((const uint8_t*)&v, 10, cur));

    char b[32]; HomeLayout n; snprintf(n.virt_name[1], HOME_VIRT_NAME, "GEAR");
    CHECK(strcmp(home_virt_label(&n, 1, b, sizeof b), "GEAR") == 0);
    CHECK(strcmp(home_virt_label(&n, 0, b, sizeof b), "Virt 1") == 0);
    HomeLayout ax; ax.vax_kind[0] = VAX_SW6; ax.vax_value[0] = 13; ax.vax_kind[1] = VAX_SPRING; ax.vax_value[1] = 70; ax.vax_kind[2] = 9; home_sanitize(ax);
    CHECK(ax.vax_value[0] == 20); CHECK(ax.vax_value[1] == 0); CHECK(ax.vax_kind[2] == VAX_SLIDER);
    CHECK(vax_sw6_value(0) == -100 && vax_sw6_value(5) == 100 && vax_sw6_pos(-60) == 1 && vax_sw6_pos(100) == 5);
    CHECK(strcmp(home_widget_name(HW_VAX1 + 2), "Virtual axis 3") == 0 && HW_COUNT == HW_VIRT_4U + 1 && HW_VIRT_3U == HW_VIRT_2U + 1 && HW_VIRT_2U == HW_CLASSIC + 1 && strcmp(home_widget_name(HW_CLASSIC), "Classic S3 home") == 0 && strcmp(home_widget_name(HW_STICK), "Stick + channels") == 0 && strcmp(home_widget_name(HW_TIMER_HUGE), "Timer (large)") == 0);

    // picture widgets: own picture slot, splitting a shared slot, bad name, old (shorter) v3 file
    {   HomeLayout im; im.w[0][0] = HW_IMAGE; im.w[0][1] = HW_IMAGE; im.w[0][2] = HW_TIMER;
        CHECK(home_image_set(im, 0, 0, "plane.png") && im.wstart[0][0] == 1 && !strcmp(home_image_of(im, 0, 0), "plane.png"));
        CHECK(!strcmp(home_image_of(im, 0, 1), "") && !home_image_set(im, 0, 2, "x.png"));
        im.wstart[0][1] = 1; CHECK(!strcmp(home_image_of(im, 0, 1), "plane.png"));         // shared slot (e.g. a hand-written file)
        CHECK(home_image_set(im, 0, 1, "car.jpg") && im.wstart[0][1] == 2 && !strcmp(home_image_of(im, 0, 0), "plane.png"));
        CHECK(!home_image_set(im, 0, 0, "../etc/x.png") && !home_image_set(im, 0, 0, "a/b.png") && !home_image_set(im, 0, 0, ".hidden.png"));
        CHECK(home_image_set(im, 0, 0, "") && im.wstart[0][0] == 0); home_sanitize(im);
        CHECK(im.img_name[0][0] == 0 && !strcmp(im.img_name[1], "car.jpg"));                 // a slot no longer used is deleted
        im.w[0][0] = HW_NONE; home_sanitize(im); CHECK(im.w[0][0] == HW_IMAGE && !strcmp(home_image_of(im, 0, 0), "car.jpg"));   // its own after compacting too
        snprintf(im.img_name[1], HOME_IMG_NAME, "bad/name.png"); home_sanitize(im); CHECK(!strcmp(home_image_of(im, 0, 0), ""));
        HomeLayout full; for (int p = 0; p < 2; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) full.w[p][i] = HW_IMAGE;
        full.pages = 2; char nm[16]; int okc = 0;
        for (int i = 0; i < 9; i++) { snprintf(nm, sizeof nm, "p%d.png", i); if (home_image_set(full, i / 8, i % 8, nm)) okc++; }
        CHECK(okc == 8);                                                                    // at most 8 different pictures
        HomeLayout sv; sv.w[0][0] = HW_IMAGE; CHECK(home_image_set(sv, 0, 0, "plane.png"));
        HomeLayout rd; CHECK(home_from_bytes((const uint8_t*)&sv, sizeof sv, rd) && !strcmp(home_image_of(rd, 0, 0), "plane.png"));
        HomeLayout old; old.pages = 2; old.w[1][0] = HW_IMAGE;                              // a v3 file from before the picture slots
        CHECK(home_from_bytes((const uint8_t*)&old, HOME_V3_BASE, rd) && rd.pages == 2 && rd.w[1][0] == HW_IMAGE && !strcmp(home_image_of(rd, 1, 0), ""));
        CHECK(!home_from_bytes((const uint8_t*)&old, HOME_V3_BASE - 1, rd));
    }

    // per-profile storage
    {   char dir[] = "anytx_home_XXXXXX"; CHECK(mkdtemp(dir) != nullptr);
        HomeStore st; st.begin(dir); CHECK(st.layout().pages == 1 && !st.isProfile());
        st.layout().pages = 2; st.changed(true, 0); st.flush();                    // without a profile: into the default
        CHECK(st.select(0x1234, 0x5678, 10)); CHECK(!st.hasOwn() && st.layout().pages == 2);
        st.layout().vax_value[0] = 40; st.changed(false, 20); st.flush(); CHECK(!st.hasOwn());   // only positions: does not get its own
        st.layout().pages = 3; st.changed(true, 30); st.flush(); CHECK(st.hasOwn());
        CHECK(st.select(0, 0, 40)); CHECK(st.layout().pages == 2 && st.layout().vax_value[0] == 40);
        CHECK(st.select(0x1234, 0x5678, 50)); CHECK(st.layout().pages == 3);
        st.inheritNext(60); CHECK(!st.select(0xFFF0, 3, 70)); CHECK(st.hasOwn() && st.layout().pages == 3);   // new profile: carries it over
        CHECK(st.useDefault()); CHECK(st.layout().pages == 2 && !st.hasOwn());
        st.layout().pages = 4; st.changed(true, 80); st.saveAsDefault();
        CHECK(st.select(0x1234, 0x5678, 90)); CHECK(st.layout().pages == 3);
        st.forget(0x1234, 0x5678); CHECK(!st.hasOwn());
        HomeStore st2; st2.begin(dir); CHECK(st2.layout().pages == 4); CHECK(st2.select(0x1234, 0x5678, 0)); CHECK(st2.layout().pages == 4);
        st.inheritNext(100); CHECK(st.select(0, 0, 200)); CHECK(st.select(0xFFF0, 9, 6000) && !st.hasOwn());   // expired "inherit"
        char cmd[96]; snprintf(cmd, sizeof cmd, "rm -rf %s", dir); CHECK(system(cmd) == 0);
    }

    {   // standard size: 7 units = the swipe page (650 px) with the 6 + 6 px margin; the default page fills it exactly
        CHECK(home_units_px(1) == 86 && home_units_px(2) == 178 && home_units_px(HOME_PAGE_UNITS) + 12 == 650);
        HomeLayout d; CHECK(home_page_units(d, 0, 4) == HOME_PAGE_UNITS);
        HomeLayout v; v.pages = 1;
        uint8_t ws[] = { HW_VIRT_1U, HW_VIRT_2U, HW_VIRT_4U, HW_TRIMS, HW_TELEM, HW_CH_ALL };
        uint8_t cs[] = { 4, 6, 4, 0, 0, 0 };
        for (int i = 0; i < 6; i++) { v.w[0][i] = ws[i]; v.wcount[0][i] = cs[i]; v.wstart[0][i] = 0; }
        for (int i = 6; i < HOME_MAX_WIDGETS; i++) v.w[0][i] = HW_NONE;
        CHECK(home_widget_units(v, 0, 0, 4) == 1);          // 4 buttons in a row
        CHECK(home_widget_units(v, 0, 1, 4) == 2);          // 6 buttons: 3 + 3
        CHECK(home_widget_units(v, 0, 2, 4) == 4);          // 4 big buttons: 2 rows, 2 units per row
        CHECK(home_widget_units(v, 0, 3, 4) == 1 && home_widget_units(v, 0, 3, 6) == 2);   // trims: up to 4 is 1 unit
        CHECK(home_widget_units(v, 0, 4, 4) == 1 && home_widget_units(v, 0, 5, 4) == 2 && home_widget_units(v, 0, 6, 4) == 0);
        CHECK(home_page_units(v, 0, 4) == 11);
        v.wstart[0][2] = 16; v.wcount[0][2] = 4;            // from Virt 16: only 1 button fits, the height stays
        CHECK(home_widget_units(v, 0, 2, 4) == 4);
        int cols, rows; home_virt_grid(2, 8, &cols, &rows); CHECK(cols == 4 && rows == 2);
        // button widgets: 1-4 units with any number of buttons, the numbering continues; the names give the number of buttons
        {   HomeLayout q; q.pages = 1; memset(q.w[0], 0, sizeof q.w[0]); q.w[0][0] = HW_VIRT_2U; q.wcount[0][0] = 6; q.w[0][1] = HW_VIRT_3U; q.wcount[0][1] = 5; q.w[0][2] = HW_VIRT_1U; q.wcount[0][2] = 4;
            q.w[0][3] = HW_VIRT_4U; q.wcount[0][3] = 8; q.w[0][4] = HW_VIRT_2U; q.wcount[0][4] = 2; home_sanitize(q);
            int f, c; char n[40];
            CHECK(q.wcount[0][0] == 6 && q.wcount[0][1] == 4 && home_widget_units(q, 0, 0, 4) == 2 && home_widget_units(q, 0, 1, 4) == 3 && home_widget_units(q, 0, 2, 4) == 1);
            home_virt_range(q, 0, 1, &f, &c); CHECK(f == 6 && c == 4);
            home_virt_range(q, 0, 3, &f, &c); CHECK(f == 14 && c == 2 && home_widget_units(q, 0, 3, 4) == 4);      // only 2 left: the height stays
            CHECK(home_widget_units(q, 0, 4, 4) == 1);                                                             // none left: the 1-unit message
            static const int G[][3] = { { 1, 1, 1 }, { 2, 2, 1 }, { 3, 2, 2 }, { 4, 2, 2 }, { 5, 3, 2 }, { 6, 3, 2 }, { 7, 4, 2 }, { 8, 4, 2 } };
            for (auto& g : G) { for (int u = 2; u <= 4; u++) { home_virt_grid(u, g[0], &cols, &rows); CHECK(cols == g[1] && rows == g[2]); } home_virt_grid(1, g[0], &cols, &rows); CHECK(cols == g[0] && rows == 1); }
            CHECK(!strcmp(home_widget_title(q, 0, 0, n, sizeof n), "Virtual buttons (6)") && !strcmp(home_widget_name(HW_VIRT_1U), "Virtual buttons 1 u (2-8)") && !strcmp(home_widget_name(HW_VIRT_4U), "Virtual buttons 4 u (2-8)")); }
        // the two button widgets of older files: replaced by the one that looks the same, count and first button are kept
        {   static const uint8_t C[4] = { 2, 4, 6, 8 }, N1[4] = { HW_VIRT_1U, HW_VIRT_1U, HW_VIRT_2U, HW_VIRT_2U }, N4[4] = { HW_VIRT_2U, HW_VIRT_4U, HW_VIRT_4U, HW_VIRT_4U };
            HomeLayout q; q.pages = 2; memset(q.w, 0, sizeof q.w);
            for (int k = 0; k < 4; k++) { q.w[0][k] = HW_VIRT; q.w[1][k] = HW_VIRT_BIG; q.wcount[0][k] = q.wcount[1][k] = C[k]; q.wstart[0][k] = q.wstart[1][k] = (uint8_t)(k + 1); }
            HomeLayout o; CHECK(home_from_bytes((const uint8_t*)&q, sizeof q, o));
            for (int k = 0; k < 4; k++) CHECK(o.w[0][k] == N1[k] && o.w[1][k] == N4[k] && o.wcount[0][k] == C[k] && o.wcount[1][k] == C[k] && o.wstart[0][k] == k + 1 && o.wstart[1][k] == k + 1);
            HomeLayout r = o; home_sanitize(r); CHECK(!memcmp(&r, &o, sizeof r)); }
        // telemetry widget: 1-3 sensors; 0 in the older file (without tsens); a bad value is cleared; compacting carries it along
        HomeLayout t; t.pages = 1; for (int i = 0; i < HOME_MAX_WIDGETS; i++) t.w[0][i] = HW_NONE;
        t.w[0][0] = HW_NONE; t.w[0][1] = HW_TELEM; t.wstart[0][1] = TS_VOLT; t.tsens[0][1][0] = 0; t.tsens[0][1][1] = TS_LQ;
        home_sanitize(t); uint8_t ts[3];
        CHECK(t.w[0][0] == HW_TELEM && t.tsens[0][0][1] == TS_LQ && home_telem_sensors(t, 0, 0, ts) == 2 && ts[0] == TS_VOLT && ts[1] == TS_LQ);
        t.tsens[0][0][0] = 200; home_sanitize(t); CHECK(t.tsens[0][0][0] == 0);
        HomeLayout o; CHECK(home_from_bytes((const uint8_t*)&t, offsetof(HomeLayout, tsens), o) && o.w[0][0] == HW_TELEM && o.tsens[0][0][1] == 0);
        CHECK(home_from_bytes((const uint8_t*)&t, sizeof t, o) && o.tsens[0][0][1] == TS_LQ);
        home_widget_remove(t, 0, 0); CHECK(t.w[0][0] == HW_NONE && t.tsens[0][0][1] == 0);
        home_virt_grid(4, 1, &cols, &rows); CHECK(cols == 1 && rows == 1);
    }
    // the settings of the stick widgets: move together with the widget, a bad byte falls back to the default
    { HomeLayout l; l.w[0][0] = HW_TIMER; l.w[0][1] = HW_STICK; l.wcfg[0][1][0] = 3 | HCFG_INV; l.wcfg[0][1][2] = 12; l.wcfg[0][1][4] = 40;
      home_sanitize(l); bool inv; CHECK(home_cfg_ch(l, 0, 1, 0, &inv) == 2 && inv && home_cfg_trim(l, 0, 1, 2) == 0 && home_cfg_ch(l, 0, 1, 4, nullptr) == 4);
      home_widget_swap(l, 0, 0, 1); CHECK(l.w[0][0] == HW_STICK && home_cfg_ch(l, 0, 0, 0, &inv) == 2 && inv);
      l.wcfg[0][0][3] = HCFG_TRIM_NONE; CHECK(home_cfg_trim(l, 0, 0, 3) == -1 && home_cfg_trim(l, 0, 0, 2) == 0);
      { HomeLayout k; memset(k.w[0], 0, sizeof k.w[0]); k.w[0][0] = HW_CLASSIC; k.w[0][1] = HW_LINK_BAR; home_sanitize(k); CHECK(home_widget_units(k, 0, 0, 4) == 5 && home_page_units(k, 0, 4) == 6 && home_cfg_ch(k, 0, 0, 1, nullptr) == 2 && home_cfg_trim(k, 0, 0, 7) == 1); }
      HomeLayout g; CHECK(home_cfg_ch(g, 0, 0, 0, nullptr) == 3 && home_cfg_ch(g, 0, 0, 2, nullptr) == 0 && home_cfg_trim(g, 0, 0, 5) == 2); }
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}

// The model that follows EdgeTX: curves (expo, diff, functions, custom curve), validity, the GV reference,
// and the mixer (ChannelMixer::mix): input lines (the first active one), trim, mix lines (Add / Multiply / Replace,
// delay, slow), outputs (curve, subtrim, min / max scaling, direction), failsafe.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/engine/config.h"
#include "../src/engine/input.cpp"
#include "../src/engine/hid_parser.cpp"
#include "../src/engine/hal.h"
#include "../src/engine/usb_diag.h"
uint32_t sim_ms = 1000, sim_us_extra = 0;
// hardware not needed by the mixer test: empty stubs
UsbDiag g_diag;
struct NullAux : AuxPort { int available() override { return 0; } int read() override { return -1; } void begin(uint32_t, AuxFormat) override {} void end() override {} };
AuxPort& hal_aux_port() { static NullAux a; return a; }
AuxPort& hal_iox_port() { return hal_aux_port(); }
void hal_crit_enter() {} void hal_crit_exit() {} void hal_crit_enter_isr() {} void hal_crit_exit_isr() {}
uint8_t crsfCRC8(const uint8_t*, uint8_t) { return 0; }
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static int pct(uint16_t c) { int d = ((int)c - CRSF_CHANNEL_MID) * 200; return (d + (d >= 0 ? 819 : -819)) / 1639; }
static WireExpo E(uint8_t chn, uint8_t t, uint8_t i, int w = 100) { WireExpo e{}; e.chn = chn; e.src_type = t; e.src_idx = i; e.weight = (int16_t)w; e.curve = { CURVE_EXPO, 0 }; return e; }
static WireMixLine X(uint8_t d, uint8_t t, uint8_t i, int w = 100) { WireMixLine l{}; l.dest = d; l.src_type = t; l.src_idx = i; l.weight = (int16_t)w; l.curve = { CURVE_DIFF, 0 }; return l; }

int main() {
    // ── curves (EdgeTX formulas, -1024..1024) ──
    CHECK(crv_expo(512, 50) == 320 && crv_expo(1024, 50) == 1024 && crv_expo(-512, 50) == -320 && crv_expo(512, 0) == 512);
    CHECK(crv_expo(512, -50) > 512 && crv_expo(1024, -100) == 1024);                     // negative expo: the centre is more sensitive
    CHECK(crv_diff(1024, 50) == 512 && crv_diff(-1024, 50) == -1024 && crv_diff(-1024, -50) == -512);
    CHECK(crv_func(300, FN_X_GT0) == 300 && crv_func(-300, FN_X_GT0) == 0 && crv_func(-300, FN_ABS_X) == 300);
    CHECK(crv_func(10, FN_F_GT0) == 1024 && crv_func(-10, FN_F_LT0) == -1024 && crv_func(-10, FN_ABS_F) == -1024);
    WireCurve cv[CURVE_MAX]; for (auto& c : cv) c = curve_default();
    CHECK(crv_custom(512, cv[0]) == 512 && crv_custom(-1024, cv[0]) == -1024);           // a 5-point straight line
    cv[1].points = 3; cv[1].y[0] = -100; cv[1].y[1] = 0; cv[1].y[2] = 60;
    CHECK(abs(crv_custom(1024, cv[1]) - 614) <= 1 && abs(crv_custom(512, cv[1]) - 307) <= 1);
    CHECK(crv_apply(1024, { CURVE_CUSTOM, -2 }, cv) == -1024);                            // !CV2: mirrored input
    cv[2].type = 1; cv[2].points = 3; cv[2].y[0] = -100; cv[2].y[1] = 50; cv[2].y[2] = 100; cv[2].x[0] = -50;   // custom: the x of the middle point is -50
    CHECK(abs(crv_custom(-512, cv[2]) - 512) <= 1 && curve_valid(cv[2]));
    cv[3] = cv[2]; cv[3].smooth = 1; { int a = crv_custom(-256, cv[3]), b = crv_custom(-256, cv[2]); CHECK(a != b && a > 512 && a < 1024); }
    { WireCurve b = cv[2]; b.x[0] = -100; CHECK(!curve_valid(b)); b.x[0] = 20; b.points = 1; CHECK(!curve_valid(b)); }

    // ── validity and GV ──
    CHECK(expo_valid(E(0, LSO_AXIS, 0)) && !expo_valid(E(16, LSO_AXIS, 0)) && !expo_valid(E(0, LSO_CHANNEL, 0)) && !expo_valid(E(0, LSO_INPUT, 0)));
    CHECK(expo_valid(E(0, LSO_TRIM, 7)) && expo_valid(E(0, LSO_GVAR, 8)) && expo_valid(E(0, LSO_MAX, 0)) && !expo_valid(E(0, LSO_TRIM, 8)));
    CHECK(expo_valid(E(0, LSO_AXIS, 0, GV_REF + 9)) && !expo_valid(E(0, LSO_AXIS, 0, GV_REF + 10)) && expo_valid(E(0, LSO_AXIS, 0, -(GV_REF + 1))) && !expo_valid(E(0, LSO_AXIS, 0, 101)));
    CHECK(mixl_valid(X(15, LSO_INPUT, 15, 500)) && !mixl_valid(X(16, LSO_INPUT, 0)) && !mixl_valid(X(0, LSO_INPUT, 0, 501)) && !mixl_valid(X(0, LSO_TELEM, 1)));
    { WireMixLine l = X(0, LSO_AXIS, 0); l.mltpx = 3; CHECK(!mixl_valid(l)); l.mltpx = MLTPX_REPL; l.curve = { CURVE_CUSTOM, 17 }; CHECK(!mixl_valid(l)); l.curve = { CURVE_FUNC, 6 }; CHECK(mixl_valid(l)); }
    WireGVar gv[GVAR_MAX]; for (auto& g : gv) g = gvar_default();
    gv[2].value = 55; gv[3].value = 125; gv[3].prec = 1;
    CHECK(gv_resolve(GV_REF + 3, gv) == 55 && gv_resolve(-(GV_REF + 3), gv) == -55 && gv_resolve(GV_REF + 4, gv) == 13 && gv_resolve(70, gv) == 70);
    { WireGVar g = gvar_default(); g.value = 2000; CHECK(!gvar_valid(g)); g.value = 0; g.min = 10; CHECK(!gvar_valid(g)); }

    // ── the mixer ──
    ModelData md; for (auto& c : md.curve) c = curve_default();
    InputState in{}; in.connected = true; in.num_axes = 4; in.num_buttons = 8;
    ChannelMixer mx; uint16_t out[16];
    auto run = [&](int ms = 20) { for (int i = 0; i < ms; i += 10) { sim_ms += 10; mx.mix(md, in, out); } };
    // two lines on I1: 50 % with Button 1, otherwise 100 %; trim T1
    md.expo[0] = E(0, LSO_AXIS, 0, 50); md.expo[0].sw_type = LSO_BUTTON; md.expo[0].sw_idx = 0;
    md.expo[1] = E(0, LSO_AXIS, 0, 100); md.expo[1].trim = 1;
    md.mixl[0] = X(0, LSO_INPUT, 0);
    in.axes[0] = 32767; run();
    CHECK(pct(out[0]) == 100 && mx.activeLines()[0] == 1);
    in.buttons = 1; run(); CHECK(pct(out[0]) == 50 && mx.activeLines()[0] == 0);     // there is no trim on the 50% line
    in.buttons = 0; md.trims.v[0] = -20; in.axes[0] = 0; run(); CHECK(pct(out[0]) == -20);
    md.mixl[0].flags = MIXL_NO_TRIM; run(); CHECK(pct(out[0]) == 0);                    // "Include trim" off
    md.mixl[0].flags = 0; md.trims.v[0] = 0;
    // GV weight
    md.gv[0].value = 40; md.expo[1].weight = GV_REF + 1; in.axes[0] = 32767; run(); CHECK(pct(out[0]) == 40);
    md.expo[1].weight = -(GV_REF + 1); run(); CHECK(pct(out[0]) == -40);
    md.expo[1].weight = 100;
    // Multiply, Replace, the switch and the delay
    md.mixl[1] = X(0, LSO_MAX, 0, 50); md.mixl[1].mltpx = MLTPX_MUL; run(); CHECK(pct(out[0]) == 50);
    md.mixl[2] = X(0, LSO_MAX, 0, 30); md.mixl[2].mltpx = MLTPX_REPL; md.mixl[2].sw_type = LSO_BUTTON; md.mixl[2].sw_idx = 2; md.mixl[2].delay_up = 3;
    run(); CHECK(pct(out[0]) == 50);
    in.buttons = 4; run(200); CHECK(pct(out[0]) == 50); run(150); CHECK(pct(out[0]) == 30);   // 0.3 s delay
    in.buttons = 0; run(); CHECK(pct(out[0]) == 50);
    md.mixl[1] = md.mixl[2] = WireMixLine{};
    // slow: up 1 s for the full travel
    in.axes[0] = -32767; run(); md.mixl[0].slow_up = 10; in.axes[0] = 32767; run(250);
    { int p = pct(out[0]); CHECK(p > -60 && p < -40); } run(800); CHECK(pct(out[0]) == 100);
    md.mixl[0].slow_up = 0;
    // CHANNEL source: the channel of the previous cycle
    md.mixl[3] = X(1, LSO_CHANNEL, 0, 50); run(); CHECK(pct(out[1]) == 50);
    // switch source with toggle (MIXL_STICKY)
    md.mixl[4] = X(2, LSO_BUTTON, 1); md.mixl[4].flags = MIXL_STICKY; run(); CHECK(pct(out[2]) == -100);
    in.buttons = 2; run(); in.buttons = 0; run(); CHECK(pct(out[2]) == 100);
    in.buttons = 2; run(); in.buttons = 0; run(); CHECK(pct(out[2]) == -100);
    // output: min / max scales (does not clip), subtrim, direction, curve
    md.out[0].max = 60; md.out[0].min = -40; in.axes[0] = 16384; run(); CHECK(pct(out[0]) == 30);
    in.axes[0] = -32767; run(); CHECK(pct(out[0]) == -40);
    md.out[0].min = -100; md.out[0].max = 100; md.out[0].subtrim = 100; in.axes[0] = 0; run(); CHECK(pct(out[0]) == 10);
    md.out[0].subtrim = 0; md.out[0].flags = OUT_REVERSE; in.axes[0] = 32767; run(); CHECK(pct(out[0]) == -100);
    md.out[0].flags = 0; md.curve[4].points = 2; md.curve[4].y[0] = -20; md.curve[4].y[1] = 20; md.out[0].curve = 5; run(); CHECK(pct(out[0]) == 20);
    md.out[0].curve = 0;
    // failsafe: hold / value
    md.out[0].fs_mode = 1; md.out[0].fs_value = -75; run(); in.connected = false; run(); CHECK(pct(out[0]) == -75 && mx.inFailsafe());
    CHECK(pct(out[1]) == 50);                                                            // hold: the last value
    in.connected = true; run(); CHECK(!mx.inFailsafe() && pct(out[0]) == 100);

    // ── trim buttons: T1 with button 3, the step belongs to the model ──
    WireTrims tr{}; tr.step = 4; WireTrimBtns tb = trimbtns_default(); tb.up[0] = 3; tb.dn[0] = 4;
    InputState ti{}; ti.connected = true; ti.num_buttons = 8;
    ChannelMixer tm;
    ti.buttons = 0; tm.applyTrimButtons(tr, tb, ti);
    ti.buttons = 8; CHECK(tm.applyTrimButtons(tr, tb, ti) == 1 && tr.v[0] == 4);
    ti.buttons = 0; tm.applyTrimButtons(tr, tb, ti); ti.buttons = 16; tm.applyTrimButtons(tr, tb, ti); CHECK(tr.v[0] == 0);

    // ── default model: USB gamepad (AETR, Ele reversed, CH5 arming toggle) and the built-in one (virtual axes) ──
    AppConfig c; ModelData d; modelDefaults(d, c, false);
    CHECK(d.expo[1].src_type == LSO_AXIS && d.expo[1].src_idx == 1 && d.expo[1].weight == -100 && d.expo[2].src_idx == 3 && d.expo[0].trim == 1);
    CHECK(d.mixl[4].src_type == LSO_BUTTON && (d.mixl[4].flags & MIXL_STICKY) && !strncmp(d.in_name[2].name, "Thr", 3));
    modelDefaults(d, c, true); CHECK(d.expo[0].src_type == LSO_VAXIS && d.mixl[4].src_type == LSO_VIRT);
    c.pio[3].func = PanelFunc::AXIS; modelDefaults(d, c, true); CHECK(d.expo[0].src_type == LSO_PAXIS && d.expo[0].src_idx == 3 && d.expo[1].src_type == LSO_VAXIS);
    c.mode = DeviceMode::SBUS_INPUT; modelDefaults(d, c, false); CHECK(d.expo[15].src_idx == 15 && d.mixl[15].dest == 15 && d.expo[0].trim == 0);
    // normModelData: bad items cleared
    d.expo[3].chn = 40; d.mixl[2].weight = 900; d.curve[5].points = 30; d.gv[1].value = 3000; d.trims.step = 0;
    normModelData(d);
    CHECK(d.expo[3].src_type == LSO_NONE && d.mixl[2].src_type == LSO_NONE && d.curve[5].points == 5 && d.gv[1].value == 0 && d.trims.step == 1);

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}

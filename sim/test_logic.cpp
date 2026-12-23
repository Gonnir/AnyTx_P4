// Logic switches: ls_valid and the evaluation in LogicEval (functions, negation, AND, delay, pulse, sticky, timer, chaining)
#include <cstdio>
#include <cstring>
#include "../src/engine/logic_eval.h"
static int fails = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)
static WireLogic L(uint8_t f, uint8_t at, uint8_t ai, uint8_t bt, uint8_t bi, int32_t x = 0) { WireLogic l{}; l.func = f; l.a_type = at; l.a_idx = ai; l.b_type = bt; l.b_idx = bi; l.x = x; return l; }
int main() {
    // ── ls_valid ──
    CHECK(ls_valid(WireLogic{}));
    CHECK(ls_valid(L(LS_A_GT_X, LSO_AXIS, 0, 0, 0, 50)) && !ls_valid(L(LS_A_GT_X, LSO_AXIS, 0, 0, 0, 101)));
    CHECK(ls_valid(L(LS_A_LT_X, LSO_TELEM, TS_VOLT, 0, 0, 105)) && !ls_valid(L(LS_A_LT_X, LSO_TELEM, TS_FMODE, 0, 0, 0)));
    CHECK(!ls_valid(L(LS_A_GT_X, LSO_BUTTON, 0, 0, 0, 0)) && !ls_valid(L(LS_AND, LSO_AXIS, 0, LSO_BUTTON, 0)));
    CHECK(ls_valid(L(LS_AND, LSO_BUTTON, 0, LSO_LOGIC, 3)) && !ls_valid(L(LS_AND, LSO_BUTTON, 0, LSO_LOGIC, 16)));
    CHECK(!ls_valid(L(LS_ABS_GT_X, LSO_AXIS, 0, 0, 0, -5)) && ls_valid(L(LS_A_GT_X, LSO_TIMER, 1, 0, 0, -30)));
    { WireLogic t = L(LS_TIMER, 0, 0, 0, 0, 5); t.x2 = 0; CHECK(!ls_valid(t)); t.x2 = 15; CHECK(ls_valid(t)); t.neg = 0x08; CHECK(!ls_valid(t)); }
    CHECK(!ls_valid(L(LS_FUNC_COUNT, 0, 0, 0, 0)));

    InputState in{}; in.num_axes = 4; in.num_buttons = 8;
    uint16_t ch[16]; for (auto& c : ch) c = CRSF_CHANNEL_MID;
    WireTelem tm{}; int32_t tv[4] = { 0, 125, 0, 0 };
    LsInputs x; x.in = &in; x.chv = ch; x.tm = &tm; x.timer = tv;
    WireLogic ls[LS_MAX] = {};
    LogicEval ev; uint32_t t = 1000;
    auto run = [&](uint32_t dt) { t += dt; return ev.update(ls, x, t); };
    auto on = [&](int k) { return (ev.state() >> k) & 1u; };

    // a > x, |a| < x, a > b
    ls[0] = L(LS_A_GT_X, LSO_AXIS, 2, 0, 0, 50);
    ls[1] = L(LS_ABS_LT_X, LSO_AXIS, 2, 0, 0, 10);
    ls[2] = L(LS_A_GT_B, LSO_AXIS, 0, LSO_CHANNEL, 3);
    in.axes[2] = 32767 * 6 / 10; in.axes[0] = 0; ch[3] = CRSF_CHANNEL_MID - 200;
    run(10); CHECK(on(0) && !on(1) && on(2));
    in.axes[2] = -32767 / 20; in.axes[0] = -32767; run(10); CHECK(!on(0) && on(1) && !on(2));
    // telemetry: with stale data the condition is not met
    ls[3] = L(LS_A_LT_X, LSO_TELEM, TS_VOLT, 0, 0, 105);
    tm.volt_dv = 100; tm.seen = TG_BAT; tm.fresh = 0; run(10); CHECK(!on(3));
    tm.fresh = TG_BAT; run(10); CHECK(on(3));
    // timer: 125 s > 120 s
    ls[4] = L(LS_A_GT_X, LSO_TIMER, 1, 0, 0, 120); run(10); CHECK(on(4)); tv[1] = 60; run(10); CHECK(!on(4));
    // AND / OR / XOR with negation, chained to a lower-numbered switch
    ls[5] = L(LS_AND, LSO_BUTTON, 1, LSO_LOGIC, 3);
    ls[6] = L(LS_OR, LSO_BUTTON, 1, LSO_VIRT, 2); ls[6].neg = LS_NEG_B;
    ls[7] = L(LS_XOR, LSO_LOGIC, 5, LSO_BUTTON, 2);
    in.buttons = 0; in.virt = 0x4; run(10); CHECK(!on(5) && !on(6) && !on(7));
    in.buttons = 0x2; run(10); CHECK(on(5) && on(6) && on(7));      // L4 on (battery 10.0 V < 10.5)
    in.buttons = 0x2 | 0x4; run(10); CHECK(on(5) && !on(7));
    in.virt = 0; in.buttons = 0; run(10); CHECK(on(6) && !on(5));     // OR: Virt 3 negated
    // additional AND condition with negation
    ls[8] = L(LS_A_LT_X, LSO_TELEM, TS_VOLT, 0, 0, 105); ls[8].and_type = LSO_BUTTON; ls[8].and_idx = 0; ls[8].neg = LS_NEG_AND;
    in.buttons = 0x1; run(10); CHECK(!on(8)); in.buttons = 0; run(10); CHECK(on(8));
    // delay: switches on after 1.0 s, off immediately
    ls[9] = L(LS_A_GT_X, LSO_AXIS, 1, 0, 0, 50); ls[9].delay = 10;
    in.axes[1] = 32767; run(10); CHECK(!on(9)); run(900); CHECK(!on(9)); run(150); CHECK(on(9));
    in.axes[1] = 0; run(10); CHECK(!on(9));
    // duration: a 0.5 s pulse on the edge, then stays off until the condition starts again
    ls[10] = L(LS_A_GT_X, LSO_AXIS, 1, 0, 0, 50); ls[10].duration = 5;
    in.axes[1] = 32767; run(10); CHECK(on(10)); run(400); CHECK(on(10)); run(200); CHECK(!on(10)); run(2000); CHECK(!on(10));
    in.axes[1] = 0; run(10); in.axes[1] = 32767; run(10); CHECK(on(10));
    // sticky: a sets, b clears (clearing wins)
    ls[11] = L(LS_STICKY, LSO_BUTTON, 4, LSO_BUTTON, 5);
    in.buttons = 0x10; run(10); CHECK(on(11)); in.buttons = 0; run(10); CHECK(on(11));
    in.buttons = 0x30; run(10); CHECK(!on(11)); in.buttons = 0; run(10); CHECK(!on(11));
    // timer function: on 0.3 s, off 0.7 s, only while the button is pressed
    ls[12] = L(LS_TIMER, 0, 0, 0, 0, 3); ls[12].x2 = 7; ls[12].and_type = LSO_BUTTON; ls[12].and_idx = 6;
    run(10); CHECK(!on(12));
    in.buttons = 0x40; run(10); CHECK(on(12)); run(250); CHECK(on(12)); run(100); CHECK(!on(12)); run(600); CHECK(!on(12)); run(100); CHECK(on(12));
    in.buttons = 0; run(10); CHECK(!on(12));
    // on a higher-numbered switch: the state of the previous cycle (one cycle of delay)
    ls[13] = L(LS_AND, LSO_LOGIC, 14, LSO_LOGIC, 14); ls[14] = L(LS_A_GT_X, LSO_AXIS, 3, 0, 0, 0);
    in.axes[3] = 32767; run(10); CHECK(on(14) && !on(13)); run(10); CHECK(on(13));
    // reset: everything off
    ev.reset(); CHECK(ev.state() == 0);
    // panel axis only with panel_on
    ls[15] = L(LS_A_GT_X, LSO_PAXIS, 3, 0, 0, 10); in.pax[3] = 32767; in.panel_on = false; run(10); CHECK(!on(15)); in.panel_on = true; run(10); CHECK(on(15));
    printf("test_logic: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}

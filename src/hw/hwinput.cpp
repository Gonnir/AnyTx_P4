// Buttons (with pull-up, pulled to GND) and a rotary encoder. The encoder uses an interrupt, because one round of loop() can take
// as long as 30-40 ms while drawing, and the steps of a fast turn would be lost; the buttons are polled by loop() (with 20 ms filtering).
#include "log.h"
#include <Arduino.h>
#include "hwinput.h"
#include "hwinput_core.h"
#include "board_pins.h"
#include "../ui/nav.h"

namespace {
struct Btn { int pin; ui::NavKey key; BtnFilter f; };
Btn btns[] = {
    { PIN_BTN_UP,   ui::NAV_UP,   {} }, { PIN_BTN_DOWN, ui::NAV_DOWN, {} },
    { PIN_BTN_OK,   ui::NAV_OK,   {} }, { PIN_BTN_BACK, ui::NAV_BACK, {} },
    { PIN_ENC_SW,   ui::NAV_OK,   {} },
};
constexpr bool encOn = PIN_ENC_A >= 0 && PIN_ENC_B >= 0;
QuadDecoder dec;
volatile int32_t encDelta = 0;
portMUX_TYPE encMux = portMUX_INITIALIZER_UNLOCKED;

void IRAM_ATTR enc_isr() {
    int d = dec.step(gpio_get_level((gpio_num_t)PIN_ENC_A) != 0, gpio_get_level((gpio_num_t)PIN_ENC_B) != 0);
    if (d) { portENTER_CRITICAL_ISR(&encMux); encDelta += d; portEXIT_CRITICAL_ISR(&encMux); }
}
bool any = false;
}

bool hwinput_present() { return any; }

void hwinput_begin() {
    for (auto& b : btns) if (b.pin >= 0) { pinMode(b.pin, INPUT_PULLUP); any = true; }
    if (encOn) {
        pinMode(PIN_ENC_A, INPUT_PULLUP); pinMode(PIN_ENC_B, INPUT_PULLUP);
        dec.stepsPerDetent = ENC_STEPS == 2 ? 2 : 4;
        dec.step(digitalRead(PIN_ENC_A), digitalRead(PIN_ENC_B));        // initial state
        attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), enc_isr, CHANGE);
        attachInterrupt(digitalPinToInterrupt(PIN_ENC_B), enc_isr, CHANGE);
        any = true;
    }
    if (any) Log.printf("HW input: buttons up=%d down=%d ok=%d back=%d, encoder A=%d B=%d SW=%d\n", PIN_BTN_UP, PIN_BTN_DOWN, PIN_BTN_OK, PIN_BTN_BACK, PIN_ENC_A, PIN_ENC_B, PIN_ENC_SW);
}

void hwinput_poll() {
    if (!any) return;
    uint32_t now = millis();
    for (auto& b : btns) {
        if (b.pin < 0) continue;
        if (b.f.update(digitalRead(b.pin) == LOW, now)) ui::nav_key(b.key, b.f.state);
    }
    if (encOn) {
        int32_t d; portENTER_CRITICAL(&encMux); d = encDelta; encDelta = 0; portEXIT_CRITICAL(&encMux);
        if (d) ui::nav_rotate(ENC_REVERSE ? -d : d, now);
    }
}

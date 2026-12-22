#include "log.h"
#include <Arduino.h>
#include "battery.h"
#include "board_pins.h"

bool battery_present() { return PIN_VBAT_ADC >= 0; }

void battery_begin() {
    if (PIN_VBAT_ADC < 0) return;
    pinMode(PIN_VBAT_ADC, INPUT);
    analogSetPinAttenuation(PIN_VBAT_ADC, ADC_11db);       // ~0..3,1 V
    Log.printf("Battery: ADC pin %d, divider %u/%u ohm\n", PIN_VBAT_ADC, (unsigned)VBAT_R_TOP, (unsigned)VBAT_R_BOT);
}

uint32_t battery_read_adc_mv() {
    if (PIN_VBAT_ADC < 0) return 0;
    uint32_t sum = 0; for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(PIN_VBAT_ADC);   // a gyári kalibrációt használja
    return sum / 16;
}

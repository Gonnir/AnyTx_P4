#pragma once
// Battery voltage measurement (optional, PIN_VBAT_ADC in hw/board_pins.h; -1 = not wired).
#include <stdint.h>
void     battery_begin();
bool     battery_present();
uint32_t battery_read_adc_mv();      // voltage measured on the ADC pin (after the divider) in mV, average of 16 samples

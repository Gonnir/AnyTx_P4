#pragma once
// Akkufeszültség-mérés (opcionális, PIN_VBAT_ADC a hw/board_pins.h-ban; -1 = nincs bekötve).
#include <stdint.h>
void     battery_begin();
bool     battery_present();
uint32_t battery_read_adc_mv();      // az ADC lábon mért (osztó utáni) feszültség mV, 16 minta átlaga

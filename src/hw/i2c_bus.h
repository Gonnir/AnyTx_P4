#pragma once
// A lap közös I2C-busza (GT911 érintés, ES8311 kodek, ES7210, Qwiic): ESP-IDF i2c_master driver.
// Az Arduino Wire-t szándékosan nem használjuk, hogy ne keveredjen a régi és az új I2C driver.
#include <stdint.h>
#include <stddef.h>
#include "driver/i2c_master.h"

i2c_master_bus_handle_t i2c_bus();                              // első híváskor létrehozza (400 kHz)
i2c_master_dev_handle_t i2c_dev(uint8_t addr, uint32_t hz = 400000);
bool i2c_probe(uint8_t addr);
bool i2c_write(i2c_master_dev_handle_t d, const uint8_t* b, size_t n);
bool i2c_write_read(i2c_master_dev_handle_t d, const uint8_t* w, size_t wn, uint8_t* r, size_t rn);

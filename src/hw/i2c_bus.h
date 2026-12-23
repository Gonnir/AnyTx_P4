#pragma once
// The board's shared I2C bus (GT911 touch, ES8311 codec, ES7210, Qwiic): ESP-IDF i2c_master driver.
// Arduino Wire is deliberately not used, so that the old and the new I2C driver are not mixed.
#include <stdint.h>
#include <stddef.h>
#include "driver/i2c_master.h"

i2c_master_bus_handle_t i2c_bus();                              // creates it on the first call (400 kHz)
i2c_master_dev_handle_t i2c_dev(uint8_t addr, uint32_t hz = 400000);
bool i2c_probe(uint8_t addr);
bool i2c_write(i2c_master_dev_handle_t d, const uint8_t* b, size_t n);
bool i2c_write_read(i2c_master_dev_handle_t d, const uint8_t* w, size_t wn, uint8_t* r, size_t rn);

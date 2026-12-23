#include "i2c_bus.h"
#include "board_pins.h"

static i2c_master_bus_handle_t g_bus = nullptr;

i2c_master_bus_handle_t i2c_bus() {
    if (g_bus) return g_bus;
    i2c_master_bus_config_t c = {};
    c.i2c_port = I2C_NUM_0;   // the board's I2C bus (shared by the touch, the codec and the Qwiic)
    c.sda_io_num = (gpio_num_t)PIN_I2C_SDA; c.scl_io_num = (gpio_num_t)PIN_I2C_SCL;
    c.clk_source = I2C_CLK_SRC_DEFAULT; c.glitch_ignore_cnt = 7;
    c.flags.enable_internal_pullup = true;
    if (i2c_new_master_bus(&c, &g_bus) != ESP_OK) g_bus = nullptr;
    return g_bus;
}
i2c_master_dev_handle_t i2c_dev(uint8_t addr, uint32_t hz) {
    if (!i2c_bus()) return nullptr;
    i2c_device_config_t d = {};
    d.dev_addr_length = I2C_ADDR_BIT_LEN_7; d.device_address = addr; d.scl_speed_hz = hz;
    i2c_master_dev_handle_t h = nullptr;
    if (i2c_master_bus_add_device(g_bus, &d, &h) != ESP_OK) return nullptr;
    return h;
}
bool i2c_probe(uint8_t addr) { return i2c_bus() && i2c_master_probe(g_bus, addr, 50) == ESP_OK; }
bool i2c_write(i2c_master_dev_handle_t d, const uint8_t* b, size_t n) { return d && i2c_master_transmit(d, b, n, 50) == ESP_OK; }
bool i2c_write_read(i2c_master_dev_handle_t d, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
    return d && i2c_master_transmit_receive(d, w, wn, r, rn, 50) == ESP_OK;
}

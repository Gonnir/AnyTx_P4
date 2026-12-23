#pragma once
#include <Arduino.h>
// The serial log: goes to USB (USB-Serial/JTAG, in joystick mode the serial port of TinyUSB) and, if it is brought out
// on the board, to UART0 (BOARD_LOG_UART0) at the same time. So it can be read even when the only USB port belongs to the controller.
class LogPort : public Print {
public:
    void   begin();
    void   addPort(Print* p) { _extra = p; }        // once at start-up (joystick mode)
    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t* d, size_t n) override;
private:
    Print* volatile _extra = nullptr;
};
extern LogPort Log;

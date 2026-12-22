#pragma once
#include <Arduino.h>
// A soros napló: egyszerre megy a USB-re (USB-Serial/JTAG, joystick módban a TinyUSB soros portja) és, ha a lapon ki van
// vezetve, az UART0-ra (BOARD_LOG_UART0). Így akkor is olvasható, amikor az egyetlen USB-port a vezérlőé.
class LogPort : public Print {
public:
    void   begin();
    void   addPort(Print* p) { _extra = p; }        // induláskor egyszer (joystick mód)
    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t* d, size_t n) override;
private:
    Print* volatile _extra = nullptr;
};
extern LogPort Log;

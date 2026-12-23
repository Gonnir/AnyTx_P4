#include "log.h"
#include "board_pins.h"

LogPort Log;

void LogPort::begin() {
    Serial.begin(115200);
    if (BOARD_LOG_UART0) { Serial0.setTxBufferSize(1024); Serial0.begin(115200); }   // buffered: the log should not hold up the tasks
}
size_t LogPort::write(const uint8_t* d, size_t n) {
    Serial.write(d, n);
    if (BOARD_LOG_UART0) Serial0.write(d, n);
    if (Print* p = _extra) p->write(d, n);
    return n;
}

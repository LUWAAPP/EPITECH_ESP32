#pragma once
#include <stdint.h>

class PMSensor {
public:
    bool init(int rxPin, int txPin);
    // Drain UART1 each loop; sampling consumes the latest valid frame once.
    bool poll();
    bool read(uint16_t& pm25);

private:
    unsigned long lastFrame = 0;
    uint16_t latest = 0;
    bool online = false;
    bool fresh = false;
}; 
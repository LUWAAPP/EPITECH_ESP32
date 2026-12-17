#include "pm_sensor.h"
#include "../../utils/logger.h"
#include <HardwareSerial.h>
#include <PMS.h>

bool PMSensor::init(int rxPin, int txPin) {
    Serial1.begin(PMS::BAUD_RATE, SERIAL_8N1, rxPin, txPin);
    if (!Serial1) {
        LOG_E("PMS7003 UART1 failed to start");
        return false;
    }
    LOG_I("PMS7003 UART1 RX GPIO %d, 9600 8N1, receive only", rxPin);
    return true;
}

bool PMSensor::poll() {
    // The PMS7003 streams in active mode. Preserve partial frames between polls.
    static PMS parser(Serial1);
    PMS::DATA data;
    for (int remaining = Serial1.available(); remaining > 0; --remaining) {
        if (!parser.read(data)) continue;
        if (data.PM_AE_UG_2_5 > 1000) {
            LOG_W("PM2.5 out of range: %u ug/m3", data.PM_AE_UG_2_5);
            continue;
        }
        latest = data.PM_AE_UG_2_5;
        fresh = true;
        lastFrame = millis();
        if (!online) LOG_I("PMS7003 online: PM2.5 %u ug/m3", latest);
        online = true;
    }
    // Stable air can mean 2.3 seconds between frames. Allow two missed frames.
    if (online && millis() - lastFrame > 5000) {
        LOG_W("PMS7003 silent; still listening on UART1");
        online = false;
        fresh = false;
    }
    return online;
}

bool PMSensor::read(uint16_t& pm25) {
    if (!fresh) return false;
    pm25 = latest;
    fresh = false;
    return true;
}
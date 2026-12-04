// Optional Sensirion SHT31/SHT3x temperature + humidity sensor on I2C
// (address 0x44 or 0x45). Non-blocking: a measurement is started on one call
// and read ~20 ms later on a following call.
#pragma once

#include <Arduino.h>

namespace humidity {

void begin();
// Returns true when a new reading was stored.
bool poll(uint32_t nowMs);

bool present();
bool hasReading();    // a reading less than 30 s old
float temperatureC();
float relativeHumidity();

}  // namespace humidity

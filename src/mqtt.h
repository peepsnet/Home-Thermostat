// Optional MQTT client with Home Assistant discovery. Publishes a single
// "climate" entity (modes, fan, current temp, heat/cool setpoints, action)
// plus a sensor-fault binary sensor. Disabled unless enabled in settings.
//
// Matter already works with Home Assistant through its Matter integration;
// MQTT is the alternative for HA setups without a Matter server, and it also
// exposes the fan auto/on setting, which the Matter thermostat endpoint lacks.
#pragma once

#include <Arduino.h>

#include "settings.h"

namespace mqtt {

void begin(const AppConfig& cfg);
void reconfigure(const AppConfig& cfg);
void loop(uint32_t nowMs);
bool connected();

}  // namespace mqtt

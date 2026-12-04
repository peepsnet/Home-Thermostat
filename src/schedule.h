// Weekday/weekend schedule, temporary/permanent hold and Away mode. Runs on
// the thermostat itself, so it keeps working without internet or a hub once
// the clock has been set by NTP.
//
//  * At each schedule period start, the period's heat/cool setpoints apply.
//  * Changing a setpoint by hand while the schedule runs starts a temporary
//    hold that ends at the next period, unless hold is set to permanent.
//  * Away applies the away setpoints until Away is turned off, then the
//    current period (or the held setpoints) come back.
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include "settings.h"

namespace schedule {

enum class Hold : uint8_t { None = 0, Temporary = 1, Permanent = 2 };

void begin();
void loop(uint32_t nowMs, bool timeValid);

// Called by app:: when a person changes a setpoint (web, screen, MQTT, Matter).
void onManualSetpointChange();

void setHold(Hold h);
Hold hold();
void setAway(bool on);
bool away();

// Re-evaluate right away (after the schedule settings changed).
void refresh();

// For the UI: current and next period descriptions.
void stateJson(JsonObject out);

}  // namespace schedule

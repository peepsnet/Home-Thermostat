// Shared application API used by the web server, MQTT, touchscreen and
// Matter glue. Implemented in main.cpp. Every setter persists the change and
// keeps Matter in sync, so all front ends behave the same.
#pragma once

#include <ArduinoJson.h>

#include "ThermoCore.h"
#include "settings.h"

namespace app {

thermo::Controller& ctl();
AppConfig& cfg();

void setMode(thermo::Mode m);
void setCoolSetpointC(float c);
void setHeatSetpointC(float c);
void setFanAlwaysOn(bool on);

// Used by the schedule / away logic: changes setpoints without starting a hold.
void setSetpointsFromSchedule(float heatC, float coolC);

// Humidity from the optional SHT31, NAN if none.
float humidity();

// Re-apply cfg() to the controller, network, display and MQTT after a change,
// and save it. Returns false if saving to flash failed.
bool configChanged();

// Turn every relay off and hold them off (used during OTA updates).
void enterMaintenance();
void exitMaintenance();
bool inMaintenance();

// Live status for the web UI / MQTT.
void stateJson(JsonObject out);

// Current display brightness 0-100 (for the UI).
uint8_t brightness();

// Matter helpers (no-ops in the standalone build).
bool matterEnabled();
bool matterCommissioned();
String matterPairingCode();
String matterQrUrl();
void matterDecommission();

void requestReboot(uint32_t delayMs = 500);

// Serial-console test mode (fake room temperature, 30 minutes at most).
bool testActive();
uint32_t testLeftS();
float testTempC();  // NAN when the real sensor is used

}  // namespace app

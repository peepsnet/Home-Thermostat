// User-editable configuration, stored as JSON in NVS (Preferences) so it
// survives reboots and OTA updates. Edited from the web UI, the touchscreen
// and (for a few fields) MQTT.
//
// All temperatures are stored in Celsius; the UIs convert for display.
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include <vector>

constexpr size_t MAX_WIFI_NETWORKS = 5;

struct WifiNetwork {
  String ssid;
  String pass;
};

struct AppConfig {
  // --- Equipment / control ------------------------------------------------
  bool heatEnabled = true;     // W relay allowed (electric heat strips)
  bool fanWithHeat = true;     // G with W (needed for electric heat)
  float hysteresisC = 0.5f;    // switching band each side of setpoint
  float deadbandC = 2.78f;     // minimum heat-to-cool gap (5 F)
  float sensorOffsetC = 0.0f;  // calibration
  uint16_t minOffS = 300;      // compressor minimum off time
  uint16_t minOnS = 180;       // compressor minimum run time
  uint16_t fanOverrunS = 60;   // blower run-on after a call ends
  bool unitsF = true;          // display units

  // --- Network --------------------------------------------------------------
  String hostname = "thermostat";
  std::vector<WifiNetwork> wifi;      // tried in order
  String apPassword = "thermostat";   // setup hotspot password (>= 8 chars)
  String adminPassword;               // web UI / OTA password, empty = none
  String timezone = "EST5EDT,M3.2.0,M11.1.0";  // POSIX TZ string

  // --- Display ----------------------------------------------------------------
  uint8_t dayBrightness = 80;      // %
  uint8_t nightBrightness = 15;    // %
  uint16_t dayStartMin = 7 * 60;   // minutes after midnight
  uint16_t nightStartMin = 22 * 60;
  bool lightSensor = false;        // use ambient light sensor instead of schedule
  uint8_t lightOffsetPct = 20;     // keep brightness this far above ambient
  uint8_t minBrightness = 5;       // never dimmer than this

  // --- MQTT / Home Assistant -------------------------------------------------
  bool mqttEnabled = false;
  String mqttHost;
  uint16_t mqttPort = 1883;
  String mqttUser;
  String mqttPass;
  String mqttBaseTopic = "home-thermostat";
  String mqttDiscoveryPrefix = "homeassistant";
};

namespace settings {

// Load from NVS (defaults for anything missing). Never fails.
void load(AppConfig& cfg);
bool save(const AppConfig& cfg);
void factoryReset();

// Serialise. Secrets are replaced by "has*" booleans unless includeSecrets.
void toJson(const AppConfig& cfg, JsonObject out, bool includeSecrets);

// Apply only the keys present in `in`, validating each. Returns false and
// sets `err` on the first invalid value; `cfg` is left untouched then.
bool merge(AppConfig& cfg, JsonObjectConst in, String& err);

// Wi-Fi list helpers. Return false with err on invalid input.
bool upsertWifi(AppConfig& cfg, const String& ssid, const String* pass, String& err);
bool removeWifi(AppConfig& cfg, const String& ssid);

}  // namespace settings

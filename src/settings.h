// User-editable configuration, stored as JSON in NVS (Preferences) so it
// survives reboots and OTA updates. Edited from the web UI, the touchscreen
// and (for a few fields) MQTT.
//
// All temperatures are stored in Celsius; the UIs convert for display.
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include <vector>

#include "config.h"

constexpr size_t MAX_WIFI_NETWORKS = 5;
constexpr size_t SCHEDULE_PERIODS = 4;  // per day type (wake, leave, return, sleep)

struct SchedulePeriod {
  bool on = true;
  uint16_t startMin = 0;  // minutes after midnight
  float heatC = 20.0f;
  float coolC = 24.5f;
};

struct WifiNetwork {
  String ssid;
  String pass;
};

struct AppConfig {
  // --- Equipment / control ------------------------------------------------
  bool heatEnabled = true;     // W relay allowed (electric heat strips)
  bool fanWithHeat = true;     // G with W (needed for electric heat)
  // Relay inputs: true = LOW turns a relay on (most 5 V relay modules),
  // false = HIGH turns it on (transistor/MOSFET drivers, the carrier PCB).
  // Takes effect after a restart.
  bool relayActiveLow = RELAY_ACTIVE_LOW != 0;
  uint8_t board = 0;  // 0 = auto-detect, 1 = 2.8" touchscreen, 2 = devkit (no screen); restart to apply
  float hysteresisC = 0.5f;    // switching band each side of setpoint
  float deadbandC = 2.78f;     // minimum heat-to-cool gap (5 F)
  float sensorOffsetC = 0.0f;  // calibration
  uint16_t minOffS = 300;      // compressor minimum off time
  uint16_t minOnS = 180;       // compressor minimum run time
  uint16_t fanOverrunS = 60;   // blower run-on after a call ends
  bool unitsF = true;          // display units
  bool freezeProtect = true;   // heat below freezeC in any mode
  float freezeC = 7.2f;        // 45 F
  uint16_t longRunAlertMin = 120;  // alert if one call runs this long, 0 = off
  uint16_t filterHours = 300;      // fan hours between filter changes, 0 = off
  uint8_t tempSource = 0;          // 0 = DS18B20, 1 = SHT31

  // --- Schedule / away ------------------------------------------------------
  bool scheduleEnabled = false;
  SchedulePeriod weekday[SCHEDULE_PERIODS] = {
      {true, 6 * 60, 20.0f, 24.5f},    // wake   68 / 76 F
      {true, 8 * 60, 17.0f, 27.5f},    // leave  62.5 / 81.5 F
      {true, 17 * 60, 20.0f, 24.5f},   // return 68 / 76 F
      {true, 22 * 60, 18.5f, 25.5f}};  // sleep  65 / 78 F
  SchedulePeriod weekend[SCHEDULE_PERIODS] = {
      {true, 7 * 60, 20.0f, 24.5f},
      {false, 9 * 60, 20.0f, 24.5f},
      {false, 17 * 60, 20.0f, 24.5f},
      {true, 23 * 60, 18.5f, 25.5f}};
  float awayHeatC = 15.5f;  // 60 F
  float awayCoolC = 29.5f;  // 85 F

  // --- Updates ----------------------------------------------------------------
  bool updateCheck = true;  // look for new GitHub releases once a day

  // --- Network --------------------------------------------------------------
  String hostname = "thermostat";
  std::vector<WifiNetwork> wifi;      // tried in order
  String apPassword = "thermostat";   // setup hotspot password (>= 8 chars)
  String adminPassword;               // web UI / OTA password, empty = none
  String timezone = "EST5EDT,M3.2.0,M11.1.0";  // POSIX TZ string
  // Time servers (NTP), tried in order; empty entries are skipped.
  String ntp[3] = {"pool.ntp.org", "time.nist.gov", ""};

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

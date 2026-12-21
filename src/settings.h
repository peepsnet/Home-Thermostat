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

// Fahrenheit to Celsius for the defaults below, so every default is an exact
// half degree in Fahrenheit (the default unit).
constexpr float F2C(float f) { return (f - 32.0f) * 5.0f / 9.0f; }

struct SchedulePeriod {
  bool on = true;
  uint16_t startMin = 0;  // minutes after midnight
  float heatC = F2C(68);
  float coolC = F2C(76);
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
  float hysteresisC = 5.0f / 9.0f;  // switching band each side of setpoint (1 F)
  float deadbandC = 25.0f / 9.0f;   // minimum heat-to-cool gap (5 F)
  float sensorOffsetC = 0.0f;  // calibration
  uint16_t minOffS = 300;      // compressor minimum off time
  uint16_t minOnS = 180;       // compressor minimum run time
  uint16_t fanOverrunS = 60;   // blower run-on after a call ends
  bool unitsF = true;          // display units
  uint8_t rotation = 0;        // touchscreen rotation, quarter turns clockwise (0-3)
  bool freezeProtect = true;   // heat below freezeC in any mode
  float freezeC = F2C(45);
  uint16_t longRunAlertMin = 120;  // alert if one call runs this long, 0 = off
  uint16_t filterHours = 300;      // fan hours between filter changes, 0 = off
  uint8_t tempSource = 1;          // 0 = DS18B20 (boards with a probe pin), 1 = SHT3x

  // --- Schedule / away ------------------------------------------------------
  bool scheduleEnabled = false;
  SchedulePeriod weekday[SCHEDULE_PERIODS] = {
      {true, 6 * 60, F2C(68), F2C(76)},    // wake
      {true, 8 * 60, F2C(62), F2C(82)},    // leave
      {true, 17 * 60, F2C(68), F2C(76)},   // return
      {true, 22 * 60, F2C(65), F2C(78)}};  // sleep
  SchedulePeriod weekend[SCHEDULE_PERIODS] = {
      {true, 7 * 60, F2C(68), F2C(76)},
      {false, 9 * 60, F2C(68), F2C(76)},
      {false, 17 * 60, F2C(68), F2C(76)},
      {true, 23 * 60, F2C(65), F2C(78)}};
  float awayHeatC = F2C(60);
  float awayCoolC = F2C(85);

  // --- Updates ----------------------------------------------------------------
  // Wireless features and network services (Settings > Security). All on by default.
  // Changes to the ones marked "boot" take effect after the automatic restart.
  bool wifiOn = true;     // boot: the Wi-Fi radio; off also disables every network service below
  bool apOn = true;       // the setup hotspot may start
  bool bleOn = true;      // boot: Bluetooth (Matter pairing)
  bool matterOn = true;   // boot: the Matter controller (needs Wi-Fi)
  bool webOn = true;      // boot: web page and its API, OTA upload
  bool mdnsOn = true;     // boot: the thermostat.local name
  bool ntpOn = true;      // boot: clock sync
  bool improvOn = true;   // boot: Wi-Fi setup over the USB cable
  bool requirePw = false; // nothing on the web page can be changed without a web page password
  bool showDebug = false;   // show the Debugging tab on the web page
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
  uint8_t screensaverBright = 8;   // % backlight cap while the screensaver shows (1-100)
  uint16_t screensaverMin = 10;    // minutes idle before the floating-clock screensaver, 0 = off
  uint16_t dayStartMin = 7 * 60;   // minutes after midnight
  uint16_t nightStartMin = 22 * 60;
  bool lightSensor = false;        // auto-brightness: follow the ambient light sensor instead of the schedule
  uint8_t lightSensitivity = 50;   // 0-100: higher = brighter screen in dim rooms
  uint8_t minBrightness = 5;       // auto-brightness floor
  uint8_t maxBrightness = 100;     // auto-brightness ceiling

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

// Round every temperature to a .0/.5 step of the display unit (and keep the
// heat/cool gaps). merge() and load() do this; call it after changing unitsF.
void snapTemps(AppConfig& cfg);

// Wi-Fi list helpers. Return false with err on invalid input.
bool upsertWifi(AppConfig& cfg, const String& ssid, const String* pass, String& err);
bool removeWifi(AppConfig& cfg, const String& ssid);

}  // namespace settings

// ESP32-S3 thermostat: DS18B20 sensor, 24VAC relay outputs, web UI, optional
// Matter and MQTT (Home Assistant).
//
// Safety model
//  * Relay pins are driven to their OFF level before being made outputs, so
//    nothing is energised during boot. Use relay modules that are also OFF
//    while the pin floats (reset, flashing, crash) - see docs/WIRING.md.
//  * The controller boots in mode Off unless a saved mode is restored, and
//    always waits the full minimum compressor off time after boot.
//  * No valid sensor reading for 30 s, or an implausible one, turns every
//    output off until good readings return.
//  * Y and W are interlocked in software; the loop task watchdog resets the
//    chip (relays drop) if loop() ever hangs.
//  * Control runs locally. Losing Wi-Fi, Matter or MQTT never stops it: the
//    last mode and setpoints keep being followed.

#include <Arduino.h>
#include <Preferences.h>
#include <driver/gpio.h>
#include <WiFi.h>

#include "ThermoCore.h"
#include "app.h"
#include "backlight.h"
#include "board.h"
#include "config.h"
#include "gui.h"
#include "humidity.h"
#include "improv.h"
#include "mqtt.h"
#include "net.h"
#include "schedule.h"
#include "sensor.h"
#include "settings.h"
#include "stats.h"
#include "updater.h"
#include "version.h"
#include "web.h"

#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <mbedtls/platform.h>

// TLS (GitHub update check) needs two 16 kB buffers per connection, and the
// core puts them in internal RAM, which Matter, Bluetooth, Wi-Fi and the
// screen already use up (the largest free piece is ~10 kB). Send mbedTLS to
// the 2 MB PSRAM instead; internal RAM is only the fallback.
static void* tlsCalloc(size_t n, size_t size) {
  void* p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
static void tlsFree(void* p) { heap_caps_free(p); }  // works for either heap

#ifndef USE_MATTER
#define USE_MATTER 1
#endif

#if USE_MATTER
#include <Matter.h>
#include <platform/CHIPDeviceLayer.h>
#include <platform/internal/BLEManager.h>
#include <app/server/Server.h>

// Bluetooth and Wi-Fi share one radio. While Matter advertises over
// Bluetooth for pairing, Wi-Fi gets only part of the airtime, so the web page
// crawls. Once we are on our own Wi-Fi, Matter can still be paired over the
// network (it is announced there too), so Bluetooth pairing turns off.
// Pairing without Wi-Fi (setup hotspot) still uses Bluetooth.
static void matterBleAdvertising(bool on) {
  static int current = -1;
  if (current == (int)on) return;
  current = on;
  chip::DeviceLayer::PlatformMgr().LockChipStack();
  chip::DeviceLayer::ConnectivityMgr().SetBLEAdvertisingEnabled(on);
  chip::DeviceLayer::PlatformMgr().UnlockChipStack();
  Serial.printf("[matter] Bluetooth pairing %s\r\n", on ? "on" : "off");
}
// Matter's Bluetooth (NimBLE) stack keeps tens of kB of internal RAM until it
// is shut down. Once the thermostat is paired it is only needed again after a
// factory reset (and a reboot brings it back), so give that RAM back to the
// heap a little after boot. This is the same shutdown CHIP does itself when a
// pairing completes. Done on a paired device, or one that is on Wi-Fi
// (then pairing goes over the network; see matterBleAdvertising). A device
// that is not paired and has no Wi-Fi keeps Bluetooth for pairing.
static void matterBleRelease(uint32_t now) {
  static bool done = false;
  if (done || now < 45000UL) return;
  // Only once paired. An unpaired device keeps Bluetooth: Home Assistant's phone
  // app (and most controllers) commission over Bluetooth, so it must stay up.
  if (!Matter.isDeviceCommissioned()) return;
  done = true;
  const size_t freeBefore = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  const size_t bigBefore = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  chip::DeviceLayer::PlatformMgr().LockChipStack();
  chip::DeviceLayer::Internal::BLEMgr().Shutdown();
  chip::DeviceLayer::PlatformMgr().UnlockChipStack();
  Serial.printf("[heap] Bluetooth stack shut down (%s): internal free %u -> %u (the memory may take a moment to return), largest block %u -> %u\r\n",
                Matter.isDeviceCommissioned() ? "paired" : "not paired, on Wi-Fi", (unsigned)freeBefore, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)bigBefore,
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}
static MatterThermostat matterStat;
static MatterHumiditySensor matterHumidity;
static bool matterHumidityOn = false;
#endif

using thermo::Call;
using thermo::Controller;
using thermo::Mode;
using thermo::Outputs;

static bool matterRun = false;  // Matter is running (compiled in, switched on, and Wi-Fi is on)
static TempSensor sensor;
static float rawDsC = NAN;  // last DS18B20 reading before the calibration offset (debug tab)
static uint32_t rawDsAt = 0;
static Preferences prefs;  // "thermo": mode, setpoints, fan
static AppConfig config;
// The chosen source is used, except on boards without a DS18B20 pin (the
// touchscreen board), where only the SHT3x exists.
static bool tempFromSht() { return config.tempSource == 1 || board::get().onewire < 0; }
static Controller* ctlPtr = nullptr;
static Outputs applied;  // what the relays are currently doing
static bool maintenance = false;
static uint32_t rebootAt = 0;
// Wireless settings as they were at boot; changing one of these restarts the thermostat.
struct RadioBoot {
  bool wifi, ble, matter, web, mdns, ntp, improv;
};
static RadioBoot radioBoot;
static RadioBoot radioNow(const AppConfig& c) { return {c.wifiOn, c.bleOn, c.matterOn, c.webOn, c.mdnsOn, c.ntpOn, c.improvOn}; }
static bool radioChanged(const AppConfig& c) {
  const RadioBoot n = radioNow(c);
  return n.wifi != radioBoot.wifi || n.ble != radioBoot.ble || n.matter != radioBoot.matter || n.web != radioBoot.web ||
         n.mdns != radioBoot.mdns || n.ntp != radioBoot.ntp || n.improv != radioBoot.improv;
}

static inline float c2f(float c) { return c * 9.0f / 5.0f + 32.0f; }
static inline float f2c(float f) { return (f - 32.0f) * 5.0f / 9.0f; }

// ---------------------------------------------------------------------------
// Test mode (serial console only). Replaces the room temperature with a value
// typed on the console so the equipment can be exercised on the bench. It is
// never saved, so a restart always ends it, and it ends by itself after at
// most 30 minutes; it cannot be extended past that.
// ---------------------------------------------------------------------------
namespace testmode {
constexpr uint32_t MAX_MS = 30UL * 60UL * 1000UL;
static bool active = false;
static uint32_t startedAt = 0;
static uint32_t lengthMs = 0;
static float tempC = NAN;  // NAN = still using the real sensor
static uint32_t lastFeed = 0;

static uint32_t remainingMs(uint32_t now) {
  if (!active) return 0;
  const uint32_t e = now - startedAt;
  return e >= lengthMs ? 0 : lengthMs - e;
}
static void end(const char* why) {
  if (!active) return;
  active = false;
  const bool faked = !isnan(tempC);
  tempC = NAN;
  // Don't keep showing the fake value: wait for the real sensor.
  if (faked && ctlPtr) ctlPtr->clearReading();
  Serial.printf("[test] Test mode OFF (%s); back to the real sensor\r\n", why);
}
}  // namespace testmode

// ---------------------------------------------------------------------------
// Relays
// ---------------------------------------------------------------------------
// Relay polarity comes from the settings (relayActiveLow). It is read once at
// boot; a change saves and restarts so the relays never flip mid-run.
static bool relayLow = RELAY_ACTIVE_LOW != 0;
static uint8_t bootBoard = 0;  // board setting at boot; a change needs a restart
static int relayPins[] = {-1, -1, -1, -1};  // Y G W O/B, from board::get() at boot
static int& pinY = relayPins[0];
static int& pinG = relayPins[1];
static int& pinW = relayPins[2];

static void writeRelay(int pin, bool on) {
  if (pin < 0) return;
  digitalWrite(pin, (on != relayLow) ? HIGH : LOW);
}

// Before the settings are loaded the polarity is unknown, so the pins are
// left floating: an active-low module input with nothing driving it is off,
// and the active-high drivers have pull-downs.
static void relaysFloat() {
  for (int p : relayPins) {
    if (p >= 0) pinMode(p, INPUT);
  }
}

static void relaysInit() {
  relayLow = config.relayActiveLow;
  Serial.printf("[relay] %s relays\r\n", relayLow ? "active-low" : "active-high");
  for (int p : relayPins) {
    if (p < 0) continue;  // not wired on this board
    // Set the output latch first (the IDF call works before the pin is a
    // GPIO in the Arduino sense), then enable the driver, so no glitch ON.
    gpio_set_level((gpio_num_t)p, relayLow ? 1 : 0);
    pinMode(p, OUTPUT);
    writeRelay(p, false);
  }
  applied = Outputs();
}

static void applyOutputs(const Outputs& o) {
  if (o.y == applied.y && o.g == applied.g && o.w == applied.w) return;
  // Release before engage so Y and W can never overlap even for a moment.
  if (!o.y) writeRelay(pinY, false);
  if (!o.w) writeRelay(pinW, false);
  if (!o.g) writeRelay(pinG, false);
  if (o.g) writeRelay(pinG, true);
  if (o.y && !o.w) writeRelay(pinY, true);
  if (o.w && !o.y && config.heatEnabled) writeRelay(pinW, true);
  Serial.printf("[relay] Y(cooling)=%s G(fan)=%s W(heat)=%s -> %s\r\n", o.y ? "ON" : "off", o.g ? "ON" : "off",
                o.w ? "ON" : "off", thermo::systemState(o));
  applied = o;
}

// ---------------------------------------------------------------------------
// Controller settings from the app config
// ---------------------------------------------------------------------------
static thermo::Settings controllerSettings(float coolC, float heatC) {
  thermo::Settings s;
  s.coolSetpointC = coolC;
  s.heatSetpointC = heatC;
  s.hysteresisC = config.hysteresisC;
  s.autoDeadbandC = config.deadbandC;
  s.minOffMs = config.minOffS * 1000UL;
  s.minOnMs = config.minOnS * 1000UL;
  s.fanOverrunMs = config.fanOverrunS * 1000UL;
  s.fanWithHeat = config.fanWithHeat;
  s.heatEnabled = config.heatEnabled;
  s.maxSensorAgeMs = SENSOR_MAX_AGE_MS;
  s.minValidC = SENSOR_MIN_VALID_C;
  s.maxValidC = SENSOR_MAX_VALID_C;
  s.freezeProtect = config.freezeProtect;
  s.freezeC = config.freezeC;
  s.longRunAlertMs = config.longRunAlertMin * 60000UL;
  return s;
}

// ---------------------------------------------------------------------------
// Thermostat state persistence (mode, setpoints, fan)
// ---------------------------------------------------------------------------
static void saveState() {
  prefs.putUChar("mode", (uint8_t)ctlPtr->mode());
  prefs.putFloat("cool", ctlPtr->coolSetpoint());
  prefs.putFloat("heat", ctlPtr->heatSetpoint());
  prefs.putBool("fan", ctlPtr->fanAlwaysOn());
}

static void loadState() {
  uint8_t m = prefs.getUChar("mode", (uint8_t)Mode::Off);
  if (m > (uint8_t)Mode::FanOnly) m = (uint8_t)Mode::Off;
  ctlPtr->setHeatSetpoint(thermo::snapC(prefs.getFloat("heat", DEFAULT_HEAT_SETPOINT_C), config.unitsF));
  ctlPtr->setCoolSetpoint(thermo::snapC(prefs.getFloat("cool", DEFAULT_COOL_SETPOINT_C), config.unitsF));
  ctlPtr->setFanAlwaysOn(prefs.getBool("fan", false));
  ctlPtr->setMode((Mode)m);
}

// ---------------------------------------------------------------------------
// Matter glue
// ---------------------------------------------------------------------------
#if USE_MATTER
static Mode fromMatter(MatterThermostat::ThermostatMode_t m) {
  switch (m) {
    case MatterThermostat::THERMOSTAT_MODE_OFF: return Mode::Off;
    case MatterThermostat::THERMOSTAT_MODE_COOL: return Mode::Cool;
    case MatterThermostat::THERMOSTAT_MODE_HEAT: return Mode::Heat;
    case MatterThermostat::THERMOSTAT_MODE_AUTO: return Mode::Auto;
    case MatterThermostat::THERMOSTAT_MODE_FAN_ONLY: return Mode::FanOnly;
    default: return Mode::Off;  // unsupported modes fail safe
  }
}

static MatterThermostat::ThermostatMode_t toMatter(Mode m) {
  switch (m) {
    case Mode::Cool: return MatterThermostat::THERMOSTAT_MODE_COOL;
    case Mode::Heat: return MatterThermostat::THERMOSTAT_MODE_HEAT;
    case Mode::Auto: return MatterThermostat::THERMOSTAT_MODE_AUTO;
    case Mode::FanOnly: return MatterThermostat::THERMOSTAT_MODE_FAN_ONLY;
    case Mode::Off:
    default: return MatterThermostat::THERMOSTAT_MODE_OFF;
  }
}

// The heat sequence is fixed when Matter starts, so changing "heat installed"
// takes effect in Matter after a restart (the web UI says so).
static bool matterHeat = false;
// Changes from Matter controllers arrive through the endpoint's callbacks
// (on the Matter thread) and are applied in matterPoll(). The endpoint's
// getters are not used: they return a cache that starts at the library's
// defaults (24 C / 16 C) and was seen to stay there after our own writes,
// which overwrote the saved setpoints after every boot.
// Anything that arrives in the first seconds after start-up is Matter
// settling, not a user, and is ignored; then the saved settings are pushed.
static uint32_t matterSyncUntil = 0;
static bool matterSynced = false;
static volatile bool mPendMode = false, mPendCool = false, mPendHeat = false;
static volatile int mNewMode = 0;
static volatile float mNewCool = 0, mNewHeat = 0;

static void matterPushSettings() {
  if (!matterRun) return;
  if (!matterStat.setMode(toMatter(ctlPtr->mode()))) {
    Serial.printf("[matter] mode %s rejected\r\n", Controller::modeName(ctlPtr->mode()));
  }
  const bool ok = matterHeat
                      ? matterStat.setCoolingHeatingSetpoints(ctlPtr->heatSetpoint(), ctlPtr->coolSetpoint())
                      : matterStat.setCoolingSetpoint(ctlPtr->coolSetpoint());
  if (!ok) Serial.println("[matter] setpoint rejected");
}

// CHIP treats the Wi-Fi station as "enabled" whenever the radio is in STA mode
// and then calls esp_wifi_connect() itself on every disconnect, while our own
// manager (net.cpp) is also connecting. The two fight ("sta is connecting",
// NO_AP_FOUND/STA_LEAVING forever). Our manager owns the station, except when
// Matter's commissioned Wi-Fi is the only connection.
static void matterStationOwner(bool matterOwns) {
#if CHIP_DEVICE_CONFIG_ENABLE_WIFI_STATION
  static int current = -1;
  if (current == (int)matterOwns) return;
  current = matterOwns;
  chip::DeviceLayer::PlatformMgr().LockChipStack();
  chip::DeviceLayer::ConnectivityMgr().SetWiFiStationMode(
      matterOwns ? chip::DeviceLayer::ConnectivityManager::kWiFiStationMode_Enabled
                 : chip::DeviceLayer::ConnectivityManager::kWiFiStationMode_ApplicationControlled);
  chip::DeviceLayer::PlatformMgr().UnlockChipStack();
  Serial.printf("[wifi] Wi-Fi station is managed by %s\r\n", matterOwns ? "Matter" : "the thermostat");
#endif
}

static void matterSetup() {
  matterHeat = config.heatEnabled;
  if (matterHeat) {
    matterStat.begin(MatterThermostat::THERMOSTAT_SEQ_OP_COOLING_HEATING,
                     MatterThermostat::THERMOSTAT_AUTO_MODE_ENABLED);
  } else {
    matterStat.begin(MatterThermostat::THERMOSTAT_SEQ_OP_COOLING,
                     MatterThermostat::THERMOSTAT_AUTO_MODE_DISABLED);
  }
  matterStat.onChangeMode([](MatterThermostat::ThermostatMode_t m) {
    mNewMode = (int)m;
    mPendMode = true;
    return true;
  });
  matterStat.onChangeCoolingSetpoint([](double c) {
    mNewCool = (float)c;
    mPendCool = true;
    return true;
  });
  matterStat.onChangeHeatingSetpoint([](double c) {
    mNewHeat = (float)c;
    mPendHeat = true;
    return true;
  });
  // A humidity endpoint is only added when an SHT31 is found at boot. Adding
  // one after pairing may need the device to be paired again.
  if (humidity::present()) matterHumidityOn = matterHumidity.begin(50.0);
  Matter.begin();
#if CHIP_DEVICE_CONFIG_ENABLE_WIFI_AP
  // Our setup hotspot is ours to manage: stop Matter's Wi-Fi manager from
  // switching the access point off.
  chip::DeviceLayer::PlatformMgr().LockChipStack();
  chip::DeviceLayer::ConnectivityMgr().SetWiFiAPMode(chip::DeviceLayer::ConnectivityManager::kWiFiAPMode_ApplicationControlled);
  chip::DeviceLayer::PlatformMgr().UnlockChipStack();
  Serial.println("[wifi] Matter told the setup hotspot is ours");
#endif
  matterStationOwner(false);
  matterPushSettings();  // local settings (from flash) are the truth at boot
  matterSyncUntil = millis() + 15000;

  if (!Matter.isDeviceCommissioned()) {
    Serial.println("[matter] Not commissioned. Add it in Apple Home / Google Home / Home Assistant:");
    Serial.printf("[matter] Manual pairing code: %s\r\n", Matter.getManualPairingCode().c_str());
    Serial.printf("[matter] QR code URL: %s\r\n", Matter.getOnboardingQRCodeUrl().c_str());
  }
}

// Pick up changes made from a Matter controller (phone app, hub).
static void matterPoll(uint32_t now) {
  if (!matterRun) return;
  static uint32_t lastPoll = 0;
  if (now - lastPoll < 500) return;
  lastPoll = now;

  // With no saved networks of our own, Matter's commissioned Wi-Fi is the
  // connection; don't let the Wi-Fi manager fight it with a hotspot.
  // While a controller is commissioning (fail-safe armed) it hands us a Wi-Fi
  // network over Bluetooth and Matter connects to it itself. Our own Wi-Fi
  // manager must stand down meanwhile, or it reconnects to its saved network
  // and the commissioning times out.
  chip::DeviceLayer::PlatformMgr().LockChipStack();
  const bool commissioning = chip::Server::GetInstance().GetFailSafeContext().IsFailSafeArmed();
  chip::DeviceLayer::PlatformMgr().UnlockChipStack();
  // Unpaired, within the pairing hold: Matter owns the station the whole time, so
  // the ownership does not flip (each flip reconfigures Wi-Fi mid-pairing).
  const bool pairingHold = !Matter.isDeviceCommissioned() && config.bleOn && now < 600000UL;
  const bool matterWifi = commissioning || pairingHold || (Matter.isDeviceCommissioned() && config.wifi.empty());
  net::setExternallyManaged(matterWifi);
  matterStationOwner(matterWifi);
  matterBleRelease(now);
  if (now >= 600000UL || Matter.isDeviceCommissioned()) net::hold(false);
  if (!Matter.isDeviceCommissioned()) matterBleAdvertising(config.bleOn);

  if ((int32_t)(now - matterSyncUntil) < 0 || !matterSynced) {
    mPendMode = mPendCool = mPendHeat = false;  // start-up noise, not a user
    if ((int32_t)(now - matterSyncUntil) >= 0) {
      matterSynced = true;
      matterPushSettings();  // the saved settings are the truth
      Serial.printf("[matter] synced: mode=%s cool=%.1fF heat=%.1fF\r\n", Controller::modeName(ctlPtr->mode()),
                    c2f(ctlPtr->coolSetpoint()), c2f(ctlPtr->heatSetpoint()));
    }
    return;
  }

  bool changed = false;
  if (mPendMode) {
    mPendMode = false;
    const Mode m = fromMatter((MatterThermostat::ThermostatMode_t)mNewMode);
    if (m != ctlPtr->mode()) {
      ctlPtr->setMode(m);
      changed = true;
    }
  }
  // Setpoints from Matter are rounded to a half degree; if that moved them,
  // the rounded values are sent back so Matter shows what is really used.
  bool snapped = false;
  if (mPendCool) {
    mPendCool = false;
    const float cool = mNewCool;
    const float s = thermo::snapC(cool, config.unitsF);
    if (fabsf(s - ctlPtr->coolSetpoint()) > 0.01f) {
      ctlPtr->setCoolSetpoint(s);
      changed = true;
    }
    snapped |= fabsf(s - cool) > 0.02f;
  }
  if (mPendHeat && matterHeat) {
    mPendHeat = false;
    const float heat = mNewHeat;
    const float s = thermo::snapC(heat, config.unitsF);
    if (fabsf(s - ctlPtr->heatSetpoint()) > 0.01f) {
      ctlPtr->setHeatSetpoint(s);
      changed = true;
    }
    snapped |= fabsf(s - heat) > 0.02f;
  }
  if (snapped && !changed) matterPushSettings();
  if (changed) {
    if (snapped) matterPushSettings();
    schedule::onManualSetpointChange();
    Serial.printf("[matter] mode=%s cool=%.1fF heat=%.1fF\r\n", Controller::modeName(ctlPtr->mode()),
                  c2f(ctlPtr->coolSetpoint()), c2f(ctlPtr->heatSetpoint()));
    saveState();
  }
}

static void matterReportTemperature(float c, uint32_t now) {
  if (!matterRun) return;
  static float lastSent = -1000.0f;
  static uint32_t lastSentAt = 0;
  if (fabsf(c - lastSent) >= 0.1f || now - lastSentAt >= MATTER_REPORT_MS) {
    matterStat.setLocalTemperature(c);
    lastSent = c;
    lastSentAt = now;
  }
}
#endif  // USE_MATTER

// ---------------------------------------------------------------------------
// app:: API shared by web, MQTT, touchscreen
// ---------------------------------------------------------------------------
namespace app {

Controller& ctl() { return *ctlPtr; }
AppConfig& cfg() { return config; }

static void localChanged() {
  saveState();
#if USE_MATTER
  matterPushSettings();
#endif
}

void setMode(Mode m) {
  ctlPtr->setMode(m);
  localChanged();
}
void setCoolSetpointC(float c) {
  if (c < 10 || c > 35) return;
  ctlPtr->setCoolSetpoint(thermo::snapC(c, config.unitsF));
  schedule::onManualSetpointChange();
  localChanged();
}
void setHeatSetpointC(float c) {
  if (c < 7 || c > 32) return;
  ctlPtr->setHeatSetpoint(thermo::snapC(c, config.unitsF));
  schedule::onManualSetpointChange();
  localChanged();
}
void setSetpointsFromSchedule(float heatC, float coolC) {
  ctlPtr->setHeatSetpoint(thermo::snapC(heatC, config.unitsF));
  ctlPtr->setCoolSetpoint(thermo::snapC(coolC, config.unitsF));  // cool wins if the gap is too small
  localChanged();
}
float humidity() { return humidity::hasReading() ? humidity::relativeHumidity() : NAN; }
void setFanAlwaysOn(bool on) {
  ctlPtr->setFanAlwaysOn(on);
  saveState();
}

bool configChanged() {
  if (config.relayActiveLow != relayLow || config.board != bootBoard) {
    // Relay type changed: everything off, save, restart with the new polarity.
    applyOutputs(Outputs());
    maintenance = true;  // keep them off until the restart
    relaysFloat();
    const bool ok = settings::save(config);
    Serial.println("[relay] relay type or board changed, restarting");
    requestReboot(1500);
    return ok;
  }
  if (radioChanged(config)) {
    // A wireless feature was switched on or off: save and restart to apply it.
    applyOutputs(Outputs());
    maintenance = true;  // keep the relays off until the restart
    const bool ok = settings::save(config);
    Serial.println("[radio] wireless settings changed, restarting");
    requestReboot(1500);
    return ok;
  }
  // Display units may have changed: keep the setpoints on half degrees.
  ctlPtr->applySettings(controllerSettings(thermo::snapC(ctlPtr->coolSetpoint(), config.unitsF),
                                           thermo::snapC(ctlPtr->heatSetpoint(), config.unitsF)));
  net::reconfigure(config);
  mqtt::reconfigure(config);
  localChanged();  // setpoints may have moved to respect a new deadband
  schedule::refresh();
  return settings::save(config);
}

void enterMaintenance() {
  maintenance = true;
  stats::save();
  applyOutputs(Outputs());
}
void exitMaintenance() { maintenance = false; }
bool inMaintenance() { return maintenance; }

uint8_t brightness() { return backlight::level(); }

bool testActive() { return testmode::active; }
uint32_t testLeftS() { return testmode::remainingMs(millis()) / 1000; }
float testTempC() { return testmode::active ? testmode::tempC : NAN; }

static const char* modeKey(Mode m) {
  switch (m) {
    case Mode::Cool: return "cool";
    case Mode::Heat: return "heat";
    case Mode::Auto: return "auto";
    case Mode::FanOnly: return "fan";
    default: return "off";
  }
}

// Raw readings and relay pin states for the web page's Debugging tab.
static void debugJson(JsonObject d, uint32_t now) {
  Controller& c = *ctlPtr;
  JsonObject ds = d["ds18b20"].to<JsonObject>();
  ds["pin"] = board::get().onewire;
  ds["found"] = sensor.present();
  ds["devices"] = sensor.deviceCount();
  if (!isnan(rawDsC)) {
    ds["rawC"] = rawDsC;
    ds["ageS"] = (now - rawDsAt) / 1000;
  }
  JsonObject sht = d["sht31"].to<JsonObject>();
  sht["found"] = humidity::present();
  sht["reading"] = humidity::hasReading();
  if (humidity::hasReading()) {
    sht["tempC"] = humidity::temperatureC();
    sht["rh"] = humidity::relativeHumidity();
  }
  d["tempSource"] = tempFromSht() ? "SHT3x" : "DS18B20";
  d["offsetC"] = config.sensorOffsetC;
  if (c.hasReading()) d["usedC"] = c.temperature();
  d["fault"] = c.sensorFault();

  JsonObject r = d["relays"].to<JsonObject>();
  r["activeLow"] = relayLow;
  r["state"] = thermo::systemState(applied);
  r["wantState"] = thermo::systemState(c.outputs());
  const Outputs want = c.outputs();
  struct RelayRow {
    const char* name;
    int pin;
    bool want, applied;
  };
  const RelayRow rl[] = {
      {"Y (cool)", pinY, want.y, applied.y},
      {"G (fan)", pinG, want.g, applied.g},
      {"W (heat)", pinW, want.w, applied.w},
      {"O/B", relayPins[3], false, false},
  };
  JsonArray arr = r["list"].to<JsonArray>();
  for (const RelayRow& x : rl) {
    JsonObject e = arr.add<JsonObject>();
    e["name"] = x.name;
    e["pin"] = x.pin;
    if (x.pin < 0) continue;
    const int level = gpio_get_level((gpio_num_t)x.pin);
    e["level"] = level;
    e["energised"] = (level != 0) != relayLow;  // what the pin is doing to the relay
    e["want"] = x.want;                         // what the controller asks for
    e["applied"] = x.applied;                   // what the firmware last commanded
  }

  JsonObject s = d["system"].to<JsonObject>();
  s["rssi"] = net::rssi();
  s["heap"] = ESP.getFreeHeap();
  s["heapMin"] = ESP.getMinFreeHeap();
  s["psram"] = ESP.getFreePsram();
  s["chipC"] = temperatureRead();
  s["ambient"] = backlight::ambientPercent();
  s["backlight"] = backlight::level();
  int rx, ry, tx, ty;
  uint32_t age;
  uint8_t rot;
  if (gui::touchInfo(rx, ry, tx, ty, age, rot)) {
    JsonObject t = d["touch"].to<JsonObject>();
    t["rawX"] = rx;
    t["rawY"] = ry;
    t["x"] = tx;
    t["y"] = ty;
    t["ageS"] = age / 1000;
    t["rotation"] = rot * 90;
  }
}

void stateJson(JsonObject o) {
  const uint32_t now = millis();
  Controller& c = *ctlPtr;
  o["version"] = FW_VERSION;
  o["variant"] = FW_VARIANT;
  o["board"] = board::get().name;
  o["boardAuto"] = board::autoDetected();
  o["commit"] = FW_COMMIT;
  o["hostname"] = config.hostname;
  o["uptimeS"] = now / 1000;
  if (net::timeValid()) {
    struct tm tmv;
    char buf[24];
    if (getLocalTime(&tmv, 0) && strftime(buf, sizeof buf, "%a %I:%M %p", &tmv)) o["time"] = buf;
  }
  o["mode"] = modeKey(c.mode());
  o["fanOn"] = c.fanAlwaysOn();
  o["hasTemp"] = c.hasReading();
  if (c.hasReading()) o["tempC"] = c.temperature();
  o["fault"] = c.sensorFault();
  o["call"] = Controller::callName(c.call());
  o["y"] = applied.y;
  o["g"] = applied.g;
  o["w"] = applied.w;
  o["coolC"] = c.coolSetpoint();
  o["heatC"] = c.heatSetpoint();
  o["deadbandC"] = config.deadbandC;
  o["lockoutS"] = c.lockoutRemainingMs(now) / 1000;
  o["heatEnabled"] = config.heatEnabled;
  o["unitsF"] = config.unitsF;
  o["maintenance"] = maintenance;
  if (testmode::active) {
    JsonObject t = o["test"].to<JsonObject>();
    t["leftS"] = testmode::remainingMs(now) / 1000;
    if (!isnan(testmode::tempC)) t["tempC"] = testmode::tempC;
  }
  o["freezeProtecting"] = c.freezeProtecting();
  o["longRunAlert"] = c.longRunAlert();
  o["longRunAlertMin"] = config.longRunAlertMin;
  const float rh = humidity();
  if (!isnan(rh)) o["humidity"] = roundf(rh);
  o["humiditySensor"] = humidity::present();
  JsonObject f = o["filter"].to<JsonObject>();
  f["hours"] = roundf(stats::filterHoursUsed() * 10) / 10;
  f["limit"] = config.filterHours;
  f["due"] = stats::filterDue(config.filterHours);
  schedule::stateJson(o["schedule"].to<JsonObject>());
  updater::stateJson(o["update"].to<JsonObject>());

  JsonObject w = o["wifi"].to<JsonObject>();
  w["connected"] = net::connected();
  w["ssid"] = net::ssid();
  w["ip"] = net::ip();
  w["rssi"] = net::rssi();
  w["ap"] = net::apActive();
  w["apSsid"] = net::apSsid();

  JsonObject m = o["matter"].to<JsonObject>();
  m["enabled"] = matterEnabled();
  if (matterEnabled()) {
    m["commissioned"] = matterCommissioned();
    m["code"] = matterPairingCode();
    m["qr"] = matterQrUrl();
  }
  JsonObject q = o["mqtt"].to<JsonObject>();
  q["enabled"] = config.mqttEnabled;
  q["connected"] = mqtt::connected();
  JsonObject d = o["display"].to<JsonObject>();
  d["brightness"] = backlight::level();
  d["ambient"] = backlight::ambientPercent();

  o["showDebug"] = config.showDebug;
  if (config.showDebug) debugJson(o["debug"].to<JsonObject>(), now);
}

bool matterEnabled() { return matterRun; }
#if USE_MATTER
bool matterCommissioned() { return matterRun && Matter.isDeviceCommissioned(); }
String matterPairingCode() { return matterRun ? Matter.getManualPairingCode() : String(); }
String matterQrUrl() { return matterRun ? Matter.getOnboardingQRCodeUrl() : String(); }
void matterDecommission() {
  if (!matterRun) return;
  applyOutputs(Outputs());
  Matter.decommission();
}
#else
bool matterCommissioned() { return false; }
String matterPairingCode() { return String(); }
String matterQrUrl() { return String(); }
void matterDecommission() {}
#endif

void requestReboot(uint32_t delayMs) {
  stats::save();
  rebootAt = millis() + delayMs + 1;
}

}  // namespace app

// ---------------------------------------------------------------------------
// Status LED (on-board RGB, boards without a display)
// ---------------------------------------------------------------------------
static void updateLed(uint32_t now) {
#if defined(RGB_BUILTIN)
  if (!board::get().rgbLed) return;
  static uint32_t last = 0;
  if (now - last < 250) return;
  last = now;
  const uint8_t b = 24;  // keep it dim
  if (ctlPtr->sensorFault()) {
    const bool on = (now / 500) % 2;
    rgbLedWrite(RGB_BUILTIN, on ? b : 0, 0, on ? b : 0);  // blinking magenta
  } else if (applied.y) {
    rgbLedWrite(RGB_BUILTIN, 0, 0, b);  // blue: cooling
  } else if (applied.w) {
    rgbLedWrite(RGB_BUILTIN, b, 0, 0);  // red: heating
  } else if (applied.g) {
    rgbLedWrite(RGB_BUILTIN, 0, b / 2, b / 2);  // cyan: fan only
  } else {
    rgbLedWrite(RGB_BUILTIN, 0, 4, 0);  // dim green: idle
  }
#else
  (void)now;
#endif
}

// ---------------------------------------------------------------------------
// BOOT button: hold 5 s to clear Matter pairing (factory reset)
// ---------------------------------------------------------------------------
static void pollButton(uint32_t now) {
  static uint32_t pressedAt = 0;
  static bool pressed = false;
  const bool down = digitalRead(PIN_BUTTON) == LOW;
  if (down && !pressed) {
    pressed = true;
    pressedAt = now;
  } else if (!down) {
    pressed = false;
  } else if (now - pressedAt > 5000) {
    pressedAt = now;  // don't repeat while still held
#if USE_MATTER
    Serial.println("[matter] Decommissioning (factory reset of pairing)...");
    app::matterDecommission();
#endif
  }
}

template <typename F>
static void timed(const char* name, F f) {
  const uint32_t t0 = millis();
  f();
  const uint32_t dt = millis() - t0;
  if (dt > 500) Serial.printf("[slow] %s took %lu ms\r\n", name, (unsigned long)dt);
}

// ---------------------------------------------------------------------------
// Serial console
// ---------------------------------------------------------------------------
static void printStatus(uint32_t now) {
  Serial.printf("[status] mode=%s fan=%s call=%s temp=%s cool=%.1fF heat=%.1fF lockout=%lus fault=%d Y(cool)=%s G(fan)=%s W(heat)=%s state=%s ip=%s\r\n",
                Controller::modeName(ctlPtr->mode()), ctlPtr->fanAlwaysOn() ? "on" : "auto",
                Controller::callName(ctlPtr->call()),
                ctlPtr->hasReading() ? String(c2f(ctlPtr->temperature()), 1).c_str() : "--",
                c2f(ctlPtr->coolSetpoint()), c2f(ctlPtr->heatSetpoint()),
                (unsigned long)(ctlPtr->lockoutRemainingMs(now) / 1000), ctlPtr->sensorFault(), applied.y ? "ON" : "off",
                applied.g ? "ON" : "off", applied.w ? "ON" : "off", thermo::systemState(applied), net::ip().c_str());
  if (testmode::active) {
    Serial.printf("[test] TEST MODE ON, %lu s left, room temp %s\r\n",
                  (unsigned long)(testmode::remainingMs(now) / 1000),
                  isnan(testmode::tempC) ? "from sensor" : (String(c2f(testmode::tempC), 1) + "F (fake)").c_str());
  }
  Serial.printf("[heap] internal free=%u min=%u largest=%u  psram free=%u\r\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

// Temperatures default to Fahrenheit; add a trailing "c" for Celsius.
static bool parseTemp(String v, float& outC) {
  v.trim();
  v.toLowerCase();
  if (v.length() == 0) return false;
  const bool celsius = v.endsWith("c");
  if (celsius || v.endsWith("f")) v.remove(v.length() - 1);
  const float x = v.toFloat();
  outC = celsius ? x : f2c(x);
  return outC >= 7.0f && outC <= 35.0f;  // 45-95 F
}

static void handleCommand(String line, uint32_t now) {
  line.trim();
  if (line.length() == 0) return;
  const int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp);
  cmd.toLowerCase();
  const String arg = sp < 0 ? String() : line.substring(sp + 1);  // keeps case (SSIDs)
  String argL = arg;
  argL.toLowerCase();

  if (cmd == "status" || cmd == "s") {
    printStatus(now);
  } else if (cmd == "version") {
    Serial.printf("Home Thermostat %s (%s, %s)\r\n", FW_VERSION, FW_VARIANT, FW_COMMIT);
  } else if (cmd == "mode") {
    Mode m;
    if (argL == "off") m = Mode::Off;
    else if (argL == "cool") m = Mode::Cool;
    else if (argL == "heat") m = Mode::Heat;
    else if (argL == "auto") m = Mode::Auto;
    else if (argL == "fan") m = Mode::FanOnly;
    else {
      Serial.println("usage: mode off|cool|heat|auto|fan");
      return;
    }
    app::setMode(m);
    if (ctlPtr->mode() != m) Serial.println("heat is disabled in settings");
    printStatus(now);
  } else if (cmd == "fan") {
    app::setFanAlwaysOn(argL == "on");
    printStatus(now);
  } else if (cmd == "cool" || cmd == "heat") {
    float c;
    if (!parseTemp(argL, c)) {
      Serial.println("usage: cool 76   (F)  or  cool 24.5c");
      return;
    }
    if (cmd == "cool") app::setCoolSetpointC(c);
    else app::setHeatSetpointC(c);
    printStatus(now);
  } else if (cmd == "wifi") {
    // wifi <ssid> <password>   (quote-free; the last word is the password)
    const int last = arg.lastIndexOf(' ');
    String err;
    const String ssid = last < 0 ? arg : arg.substring(0, last);
    const String pass = last < 0 ? String() : arg.substring(last + 1);
    if (settings::upsertWifi(config, ssid, &pass, err)) {
      app::configChanged();
      Serial.printf("Saved \"%s\"\r\n", ssid.c_str());
    } else {
      Serial.println(err);
    }
  } else if (cmd == "reboot" || cmd == "restart") {
    Serial.println("Rebooting...");
    app::requestReboot(300);
  } else if (cmd == "test") {
    String sub = argL, rest;
    const int sp2 = sub.indexOf(' ');
    if (sp2 >= 0) {
      rest = sub.substring(sp2 + 1);
      sub = sub.substring(0, sp2);
    }
    if (sub == "on") {
      long mins = rest.length() ? rest.toInt() : 30;
      if (mins < 1 || mins > 30) {
        Serial.println("Test mode runs 1-30 minutes: test on [minutes]");
        return;
      }
      // Starting again restarts the clock but never beyond 30 minutes from now.
      testmode::active = true;
      testmode::startedAt = now;
      testmode::lengthMs = min((uint32_t)mins * 60000UL, testmode::MAX_MS);
      Serial.printf("[test] Test mode ON for %ld min. 'test temp 80' sets the room temperature, 'test off' ends it.\r\n", mins);
    } else if (sub == "off") {
      if (!testmode::active) Serial.println("Test mode is not on");
      testmode::end("turned off");
    } else if (sub == "temp") {
      if (!testmode::active) {
        Serial.println("Start test mode first: test on [minutes]");
        return;
      }
      if (rest == "off" || rest == "sensor") {
        if (!isnan(testmode::tempC)) ctlPtr->clearReading();
        testmode::tempC = NAN;
        Serial.println("[test] Room temperature from the real sensor again");
        return;
      }
      float c;
      rest.trim();
      const bool celsius = rest.endsWith("c");
      if (celsius || rest.endsWith("f")) rest.remove(rest.length() - 1);
      if (rest.length() == 0) {
        Serial.println("usage: test temp 80   (F)  or  test temp 26.5c  or  test temp off");
        return;
      }
      c = celsius ? rest.toFloat() : f2c(rest.toFloat());
      if (c < 0.0f || c > 45.0f) {
        Serial.println("Test temperature must be 32-113 F (0-45 C)");
        return;
      }
      testmode::tempC = thermo::snapC(c, config.unitsF);
      testmode::lastFeed = now - SENSOR_PERIOD_MS;  // use it right away
      Serial.printf("[test] Room temperature set to %.1fF (fake)\r\n", c2f(testmode::tempC));
    } else if (sub == "lockout") {
      if (!testmode::active) {
        Serial.println("Start test mode first: test on [minutes]");
        return;
      }
      if (ctlPtr->call() != Call::None) {
        Serial.println("Equipment is running; the lockout only applies while idle");
        return;
      }
      ctlPtr->clearLockout(now);
      Serial.println("[test] Compressor wait cleared (normally 5 min to protect the compressor)");
    } else if (sub == "" || sub == "status") {
      if (!testmode::active) Serial.println("Test mode is off");
      printStatus(now);
    } else {
      Serial.println("usage: test on [1-30 min] | test off | test temp <F>|<C>c|off | test lockout | test status");
      return;
    }
    if (sub != "" && sub != "status") printStatus(now);
  } else if (cmd == "radios") {
    // Recovery path: "radios on" switches every wireless feature and service back on.
    if (argL == "on") {
      config.wifiOn = config.apOn = config.bleOn = config.matterOn = config.webOn = true;
      config.mdnsOn = config.ntpOn = config.improvOn = true;
      Serial.println("[radio] all wireless features switched on");
      app::configChanged();
      app::requestReboot(500);
    } else {
      Serial.printf("wifi=%d hotspot=%d bluetooth=%d matter=%d web=%d mdns=%d ntp=%d improv=%d mqtt=%d updatecheck=%d\r\n",
                    config.wifiOn, config.apOn, config.bleOn, config.matterOn, config.webOn, config.mdnsOn, config.ntpOn,
                    config.improvOn, config.mqttEnabled, config.updateCheck);
      Serial.println("radios on = switch everything back on and restart");
    }
  } else if (cmd == "hotspot") {
    net::restartAp();
    Serial.printf("hotspot=%s\r\n", net::apActive() ? "on" : "off");
  } else if (cmd == "ip") {
    static const char* modes[] = {"off", "sta", "ap", "ap+sta"};
    const int wm = (int)WiFi.getMode();
    Serial.printf("ip=%s ssid=%s hotspot=%s wifiMode=%s apClients=%d channel=%d\r\n", net::ip().c_str(),
                  net::ssid().c_str(), net::apActive() ? net::apSsid().c_str() : "off",
                  wm >= 0 && wm <= 3 ? modes[wm] : "?", WiFi.softAPgetStationNum(), (int)WiFi.channel());
#if USE_MATTER
  } else if (cmd == "pair") {
    Serial.printf("commissioned=%d connected=%d code=%s\r\n", Matter.isDeviceCommissioned(),
                  Matter.isDeviceConnected(), Matter.getManualPairingCode().c_str());
    Serial.printf("QR: %s\r\n", Matter.getOnboardingQRCodeUrl().c_str());
#endif
  } else {
    Serial.println("commands: status | version | ip | mode off|cool|heat|auto|fan | fan auto|on | cool <F> | heat <F> | wifi <ssid> <password> | hotspot | radios [on] | pair | reboot");
    Serial.println("testing:  test on [1-30 min] | test temp <F> (or 26.5c, or off) | test lockout | test off | test status");
    Serial.println("          Test mode fakes the room temperature, ends by itself after 30 min at most, and never survives a restart.");
  }
}

static void pollSerial(uint32_t now) {
  static String buf;
  while (Serial.available()) {
    String text;  // bytes that are not part of an Improv packet
    if (config.improvOn) {
      improv::feed((uint8_t)Serial.read(), text);
    } else {
      text = String((char)Serial.read());
    }
    for (char ch : text) {
      if (ch == '\r' || ch == '\n') {
        handleCommand(buf, now);
        buf = "";
      } else if (buf.length() < 128) {
        buf += ch;
      }
    }
  }
}

// ---------------------------------------------------------------------------
void setup() {
  // Internal RAM (~320 kB) is shared by Wi-Fi, Bluetooth (Matter pairing),
  // Matter, the screen's DMA buffer and lwIP, and runs out once the web page
  // is in use. Any ordinary allocation over 64 bytes (screen widgets, JSON,
  // strings, web server, Matter's own heap use) goes to the 2 MB PSRAM
  // instead. Drivers that need internal RAM ask for it explicitly.
  if (heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0) heap_caps_malloc_extmem_enable(64);
  // Relay pins are left as they come out of reset (inputs, so relays off)
  // until the board and the relay polarity are known.
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  Serial.begin(115200);
  delay(200);
  Serial.printf("\r\nHome Thermostat %s (%s, %s) starting\r\n", FW_VERSION, FW_VARIANT, FW_COMMIT);

  if (heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0) mbedtls_platform_set_calloc_free(tlsCalloc, tlsFree);
  settings::load(config);
  bootBoard = config.board;
  radioBoot = radioNow(config);
  board::detect(config.board);
  {
    const board::Board& b = board::get();
    relayPins[0] = b.relayY;
    relayPins[1] = b.relayG;
    relayPins[2] = b.relayW;
    relayPins[3] = b.relayOB;
  }
  relaysInit();
  static Controller controller(controllerSettings(DEFAULT_COOL_SETPOINT_C, DEFAULT_HEAT_SETPOINT_C));
  ctlPtr = &controller;

  prefs.begin("thermo", false);
  loadState();
  sensor.begin(board::get().onewire);
  humidity::begin();
  backlight::begin();
  stats::begin();
  schedule::begin();

  // Matter must be started BEFORE anything touches Wi-Fi. Its Wi-Fi event
  // handler is already registered on the default event loop, and a Wi-Fi event
  // (such as the setup hotspot starting) that arrives before the CHIP stack
  // is initialised makes it abort() ("Failed to post event 49152").
#if USE_MATTER
  // ...but the Arduino Wi-Fi driver must be initialised first (STA mode only,
  // no hotspot yet), or Matter creates the default netifs and the hotspot
  // later fails with "esp_netif_create_default_wifi_ap ... (netif)".
  matterRun = config.matterOn && config.wifiOn;
  if (matterRun) {
    net::prepare();
    matterSetup();
    // Unpaired: let Matter own Wi-Fi so a controller can hand it the network (10 min).
    net::hold(!Matter.isDeviceCommissioned() && config.bleOn);
    Serial.printf("[heap] after Matter start: internal free=%u largest=%u\r\n",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  } else {
    Serial.println("[matter] Matter is switched off in Settings > Security");
  }
#endif
  net::begin(config);
  if (config.webOn && config.wifiOn) web::begin();
  else Serial.println("[web] Web page is off");
  mqtt::begin(config);
  improv::begin();
  if (board::get().display) gui::begin();

  printStatus(millis());  // includes the [heap] line: RAM left after start-up
  Serial.println("Type 'help' for commands.");
  // Reset (relays drop) if loop() hangs. 15 s instead of the default 5 s:
  // a slow web browser or Wi-Fi hiccup can hold one request a few seconds,
  // which is not a hang and should not reboot the thermostat.
  {
    esp_task_wdt_config_t wdt = {.timeout_ms = 15000, .idle_core_mask = 1 << 0, .trigger_panic = true};
    esp_task_wdt_reconfigure(&wdt);
  }
  enableLoopWDT();
}

void loop() {
  const uint32_t now = millis();

  if (testmode::active && testmode::remainingMs(now) == 0) testmode::end("time is up");

  // Room temperature from the chosen sensor (DS18B20 or SHT3x).
  float c;
  const bool dsNew = sensor.poll(now, c);
  if (dsNew) {
    rawDsC = c;
    rawDsAt = now;
  }
  const bool shtNew = humidity::poll(now);
  bool tempNew = false;
  if (tempFromSht()) {
    if (shtNew) {
      c = humidity::temperatureC();
      tempNew = true;
    }
  } else {
    tempNew = dsNew;
  }
  if (tempNew) c += config.sensorOffsetC;
  if (testmode::active && !isnan(testmode::tempC)) {
    // Test mode: the typed temperature replaces the sensor, fed at the
    // sensor's normal rate so the controller doesn't see it as stale.
    tempNew = now - testmode::lastFeed >= SENSOR_PERIOD_MS;
    if (tempNew) {
      testmode::lastFeed = now;
      c = testmode::tempC;
    }
  }
  if (tempNew) {
    ctlPtr->updateTemperature(c, now);
#if USE_MATTER
    matterReportTemperature(c, now);
#endif
  }
#if USE_MATTER
  if (shtNew && matterHumidityOn) {
    static float lastRh = -100;
    const float rh = humidity::relativeHumidity();
    if (fabsf(rh - lastRh) >= 1.0f) {
      matterHumidity.setHumidity(rh);
      lastRh = rh;
    }
  }
#endif

#if USE_MATTER
  matterPoll(now);
#endif

  const bool wasFault = ctlPtr->sensorFault();
  const Outputs o = ctlPtr->tick(now);
  applyOutputs(maintenance ? Outputs() : o);
  if (ctlPtr->sensorFault() != wasFault) {
    Serial.println(ctlPtr->sensorFault() ? "[fault] sensor fault: all outputs off" : "[fault] sensor OK");
  }

  schedule::loop(now, net::timeValid());
  {
    stats::Sample s{ctlPtr->hasReading() ? ctlPtr->temperature() : NAN, app::humidity(), ctlPtr->heatSetpoint(),
                    ctlPtr->coolSetpoint(), applied.y, applied.g, applied.w};
    stats::loop(now, applied.y, applied.g, applied.w, s, net::timeValid());
  }
  // Each step is timed; anything that holds the loop for more than half a
  // second is logged so a slow step shows up in the serial log by name.
  timed("net", [&] { net::loop(now); });
  if (config.webOn && config.wifiOn) timed("web", [] { web::loop(); });
  timed("mqtt", [&] { mqtt::loop(now); });
  if (config.improvOn) timed("improv", [&] { improv::loop(now); });
  timed("update", [&] { updater::loop(now, config.updateCheck, net::connected()); });
  backlight::loop(now, config, net::timeValid());
  timed("gui", [&] { gui::loop(now); });
  pollSerial(now);
  pollButton(now);
  updateLed(now);

  static uint32_t lastStatus = 0;
  if (now - lastStatus >= 60000) {
    lastStatus = now;
    printStatus(now);
  }
  if (rebootAt && (int32_t)(now - rebootAt) >= 0) {
    applyOutputs(Outputs());
    Serial.println("Restarting...");
    Serial.flush();
    ESP.restart();
  }
  delay(5);
}

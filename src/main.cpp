// ESP32-S3 thermostat: DS18B20 sensor, 24VAC relay outputs, optional Matter.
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
//  * Control runs locally. Losing Wi-Fi or Matter never stops it: the last
//    mode and setpoints keep being followed.

#include <Arduino.h>
#include <Preferences.h>

#include "ThermoCore.h"
#include "config.h"
#include "sensor.h"
#include "version.h"

#ifndef USE_MATTER
#define USE_MATTER 1
#endif

#if USE_MATTER
#include <Matter.h>
static MatterThermostat matterStat;
#endif

using thermo::Call;
using thermo::Controller;
using thermo::Mode;
using thermo::Outputs;

static TempSensor sensor(PIN_ONEWIRE);
static Preferences prefs;
static Controller* ctl = nullptr;
static Outputs applied;  // what the relays are currently doing

static inline float c2f(float c) { return c * 9.0f / 5.0f + 32.0f; }
static inline float f2c(float f) { return (f - 32.0f) * 5.0f / 9.0f; }

// ---------------------------------------------------------------------------
// Relays
// ---------------------------------------------------------------------------
static void writeRelay(uint8_t pin, bool on) {
  digitalWrite(pin, (on != RELAY_ACTIVE_LOW) ? HIGH : LOW);
}

static void relaysInit() {
  const uint8_t pins[] = {PIN_RELAY_Y, PIN_RELAY_G, PIN_RELAY_W, PIN_RELAY_OB};
  for (uint8_t p : pins) {
    writeRelay(p, false);  // set the output latch first...
    pinMode(p, OUTPUT);    // ...then enable the driver, so no glitch ON
    writeRelay(p, false);
  }
  applied = Outputs();
}

static void applyOutputs(const Outputs& o) {
  if (o.y == applied.y && o.g == applied.g && o.w == applied.w) return;
  // Release before engage so Y and W can never overlap even for a moment.
  if (!o.y) writeRelay(PIN_RELAY_Y, false);
  if (!o.w) writeRelay(PIN_RELAY_W, false);
  if (!o.g) writeRelay(PIN_RELAY_G, false);
  if (o.g) writeRelay(PIN_RELAY_G, true);
  if (o.y && !o.w) writeRelay(PIN_RELAY_Y, true);
  if (o.w && !o.y && HEAT_ENABLED) writeRelay(PIN_RELAY_W, true);
  Serial.printf("[relay] Y=%d G=%d W=%d\r\n", o.y, o.g, o.w);
  applied = o;
}

// ---------------------------------------------------------------------------
// Persistence (used in both builds so settings survive a reboot even before
// Matter is commissioned)
// ---------------------------------------------------------------------------
static void saveSettings() {
  prefs.putUChar("mode", (uint8_t)ctl->mode());
  prefs.putFloat("cool", ctl->coolSetpoint());
  prefs.putFloat("heat", ctl->heatSetpoint());
}

static void loadSettings() {
  uint8_t m = prefs.getUChar("mode", (uint8_t)Mode::Off);
  if (m > (uint8_t)Mode::FanOnly) m = (uint8_t)Mode::Off;
  ctl->setHeatSetpoint(prefs.getFloat("heat", DEFAULT_HEAT_SETPOINT_C));
  ctl->setCoolSetpoint(prefs.getFloat("cool", DEFAULT_COOL_SETPOINT_C));
  ctl->setMode((Mode)m);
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

static void matterPushSettings() {
  if (!matterStat.setMode(toMatter(ctl->mode()))) {
    Serial.printf("[matter] mode %s rejected\r\n", Controller::modeName(ctl->mode()));
  }
  bool ok = HEAT_ENABLED
                ? matterStat.setCoolingHeatingSetpoints(ctl->heatSetpoint(), ctl->coolSetpoint())
                : matterStat.setCoolingSetpoint(ctl->coolSetpoint());
  if (!ok) Serial.println("[matter] setpoint rejected");
}

static void matterSetup() {
  if (HEAT_ENABLED) {
    matterStat.begin(MatterThermostat::THERMOSTAT_SEQ_OP_COOLING_HEATING,
                     MatterThermostat::THERMOSTAT_AUTO_MODE_ENABLED);
  } else {
    matterStat.begin(MatterThermostat::THERMOSTAT_SEQ_OP_COOLING,
                     MatterThermostat::THERMOSTAT_AUTO_MODE_DISABLED);
  }
  Matter.begin();
  // Local settings (from flash) are the source of truth at boot.
  matterPushSettings();

  if (!Matter.isDeviceCommissioned()) {
    Serial.println("[matter] Not commissioned. Add it in Apple Home / Google Home / Home Assistant:");
    Serial.printf("[matter] Manual pairing code: %s\r\n", Matter.getManualPairingCode().c_str());
    Serial.printf("[matter] QR code URL: %s\r\n", Matter.getOnboardingQRCodeUrl().c_str());
  }
}

// Pick up changes made from a Matter controller (phone app, hub).
static void matterPoll(uint32_t now) {
  static uint32_t lastPoll = 0;
  if (now - lastPoll < 500) return;
  lastPoll = now;

  bool changed = false;
  const Mode m = fromMatter(matterStat.getMode());
  if (m != ctl->mode()) {
    ctl->setMode(m);
    changed = true;
  }
  const float cool = (float)matterStat.getCoolingSetpoint();
  if (fabsf(cool - ctl->coolSetpoint()) > 0.01f) {
    ctl->setCoolSetpoint(cool);
    changed = true;
  }
  if (HEAT_ENABLED) {
    const float heat = (float)matterStat.getHeatingSetpoint();
    if (fabsf(heat - ctl->heatSetpoint()) > 0.01f) {
      ctl->setHeatSetpoint(heat);
      changed = true;
    }
  }
  if (changed) {
    Serial.printf("[matter] mode=%s cool=%.1fF heat=%.1fF\r\n", Controller::modeName(ctl->mode()),
                  c2f(ctl->coolSetpoint()), c2f(ctl->heatSetpoint()));
    saveSettings();
  }
}

static void matterReportTemperature(float c, uint32_t now) {
  static float lastSent = -1000.0f;
  static uint32_t lastSentAt = 0;
  if (fabsf(c - lastSent) >= 0.1f || now - lastSentAt >= MATTER_REPORT_MS) {
    matterStat.setLocalTemperature(c);
    lastSent = c;
    lastSentAt = now;
  }
}
#endif  // USE_MATTER

// Apply a local change (serial console) to the controller and, if present,
// to Matter so phone apps stay in sync.
static void localChanged() {
  saveSettings();
#if USE_MATTER
  matterPushSettings();
#endif
}

// ---------------------------------------------------------------------------
// Status LED (on-board RGB)
// ---------------------------------------------------------------------------
static void updateLed(uint32_t now) {
#ifdef RGB_BUILTIN
  static uint32_t last = 0;
  if (now - last < 250) return;
  last = now;
  const uint8_t b = 24;  // keep it dim
  if (ctl->sensorFault()) {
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
    applyOutputs(Outputs());
    Matter.decommission();
#endif
  }
}

// ---------------------------------------------------------------------------
// Serial console
// ---------------------------------------------------------------------------
static void printStatus(uint32_t now) {
  Serial.printf("[status] mode=%s call=%s temp=%s cool=%.1fF heat=%.1fF lockout=%lus fault=%d Y=%d G=%d W=%d\r\n",
                Controller::modeName(ctl->mode()), Controller::callName(ctl->call()),
                ctl->hasReading() ? String(c2f(ctl->temperature()), 1).c_str() : "--",
                c2f(ctl->coolSetpoint()), c2f(ctl->heatSetpoint()),
                (unsigned long)(ctl->lockoutRemainingMs(now) / 1000), ctl->sensorFault(), applied.y, applied.g,
                applied.w);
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
  line.toLowerCase();
  if (line.length() == 0) return;
  const int sp = line.indexOf(' ');
  const String cmd = sp < 0 ? line : line.substring(0, sp);
  const String arg = sp < 0 ? String() : line.substring(sp + 1);

  if (cmd == "status" || cmd == "s") {
    printStatus(now);
  } else if (cmd == "version") {
    Serial.printf("Home Thermostat %s (%s, %s)\r\n", FW_VERSION, FW_VARIANT, FW_COMMIT);
  } else if (cmd == "mode") {
    Mode m;
    if (arg == "off") m = Mode::Off;
    else if (arg == "cool") m = Mode::Cool;
    else if (arg == "heat") m = Mode::Heat;
    else if (arg == "auto") m = Mode::Auto;
    else if (arg == "fan") m = Mode::FanOnly;
    else {
      Serial.println("usage: mode off|cool|heat|auto|fan");
      return;
    }
    ctl->setMode(m);
    if (ctl->mode() != m) Serial.println("heat is disabled in config.h (HEAT_ENABLED)");
    localChanged();
    printStatus(now);
  } else if (cmd == "cool" || cmd == "heat") {
    float c;
    if (!parseTemp(arg, c)) {
      Serial.println("usage: cool 76   (F)  or  cool 24.5c");
      return;
    }
    if (cmd == "cool") ctl->setCoolSetpoint(c);
    else ctl->setHeatSetpoint(c);
    localChanged();
    printStatus(now);
#if USE_MATTER
  } else if (cmd == "pair") {
    Serial.printf("commissioned=%d connected=%d code=%s\r\n", Matter.isDeviceCommissioned(),
                  Matter.isDeviceConnected(), Matter.getManualPairingCode().c_str());
    Serial.printf("QR: %s\r\n", Matter.getOnboardingQRCodeUrl().c_str());
#endif
  } else {
    Serial.println("commands: status | version | mode off|cool|heat|auto|fan | cool <F> | heat <F> | pair");
  }
}

static void pollSerial(uint32_t now) {
  static String buf;
  while (Serial.available()) {
    const char ch = (char)Serial.read();
    if (ch == '\r' || ch == '\n') {
      handleCommand(buf, now);
      buf = "";
    } else if (buf.length() < 64) {
      buf += ch;
    }
  }
}

// ---------------------------------------------------------------------------
void setup() {
  relaysInit();  // first thing: everything off
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  Serial.begin(115200);
  delay(200);
  Serial.printf("\r\nHome Thermostat %s (%s, %s) starting\r\n", FW_VERSION, FW_VARIANT, FW_COMMIT);

  thermo::Settings s;
  s.coolSetpointC = DEFAULT_COOL_SETPOINT_C;
  s.heatSetpointC = DEFAULT_HEAT_SETPOINT_C;
  s.hysteresisC = HYSTERESIS_C;
  s.autoDeadbandC = AUTO_DEADBAND_C;
  s.minOffMs = MIN_COMPRESSOR_OFF_MS;
  s.minOnMs = MIN_COMPRESSOR_ON_MS;
  s.fanOverrunMs = FAN_OVERRUN_MS;
  s.fanWithHeat = FAN_WITH_HEAT;
  s.heatEnabled = HEAT_ENABLED;
  s.maxSensorAgeMs = SENSOR_MAX_AGE_MS;
  s.minValidC = SENSOR_MIN_VALID_C;
  s.maxValidC = SENSOR_MAX_VALID_C;
  static Controller controller(s);
  ctl = &controller;

  prefs.begin("thermo", false);
  loadSettings();
  sensor.begin();

#if USE_MATTER
  matterSetup();
#endif

  printStatus(millis());
  Serial.println("Type 'help' for commands.");
  enableLoopWDT();  // reset (relays drop) if loop() hangs for ~5 s
}

void loop() {
  const uint32_t now = millis();

  float c;
  if (sensor.poll(now, c)) {
    ctl->updateTemperature(c, now);
#if USE_MATTER
    matterReportTemperature(c, now);
#endif
  }

#if USE_MATTER
  matterPoll(now);
#endif

  const bool wasFault = ctl->sensorFault();
  applyOutputs(ctl->tick(now));
  if (ctl->sensorFault() != wasFault) {
    Serial.println(ctl->sensorFault() ? "[fault] sensor fault: all outputs off" : "[fault] sensor OK");
  }

  pollSerial(now);
  pollButton(now);
  updateLed(now);

  static uint32_t lastStatus = 0;
  if (now - lastStatus >= 60000) {
    lastStatus = now;
    printStatus(now);
  }
  delay(10);
}

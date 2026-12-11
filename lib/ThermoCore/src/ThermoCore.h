// ThermoCore: hardware-independent thermostat control logic.
//
// Pure C++ with no Arduino dependencies, so it can be unit tested on the host
// (`pio test -e native`). Time is always passed in as a millisecond counter
// (millis() on the device); unsigned subtraction keeps it correct across the
// ~49 day wrap of a 32-bit counter.
#pragma once

#include <stdint.h>

namespace thermo {

enum class Mode : uint8_t { Off, Cool, Heat, Auto, FanOnly };

// What the controller is currently asking the equipment to do.
enum class Call : uint8_t { None, Cool, Heat };

// Logical relay states. true = "close the contact" (connect R to that wire).
struct Outputs {
  bool y = false;  // compressor / cooling
  bool g = false;  // indoor blower fan
  bool w = false;  // heat
};

// What the system is doing for a given set of outputs.
inline const char* systemState(const Outputs& o) {
  if (o.y) return "Cooling";
  if (o.w) return "Heating";
  if (o.g) return "Fan only";
  return "Idle";
}

struct Settings {
  // Setpoints in degrees Celsius.
  float coolSetpointC = 24.5f;  // ~76 F
  float heatSetpointC = 20.0f;  // ~68 F

  // Switching differential: cooling starts at setpoint + hysteresis and stops
  // at setpoint - hysteresis (mirror image for heat). 0.5 C ~= 0.9 F, so the
  // total swing is about 1.8 F, similar to a typical wall thermostat.
  float hysteresisC = 0.5f;

  // Minimum gap between heat and cool setpoints in Auto mode.
  float autoDeadbandC = 1.5f;

  // Compressor protection. The minimum off time also applies right after
  // boot, so a power blip or reboot loop can never short-cycle the compressor.
  uint32_t minOffMs = 5UL * 60UL * 1000UL;  // 5 min
  uint32_t minOnMs = 3UL * 60UL * 1000UL;   // 3 min
  bool lockoutAppliesToHeat = false;  // true for a heat pump (heat = compressor)

  // Keep the blower running briefly after cooling ends to pull the remaining
  // cold off the evaporator coil (and after heat when fanWithHeat, to clear
  // residual heat off electric strips). 0 disables.
  uint32_t fanOverrunMs = 60UL * 1000UL;

  // Gas furnaces run their own blower on a W call, so G is left off for heat.
  // Electric heat (strips in an air handler) should set this true so the
  // thermostat calls the blower together with W.
  bool fanWithHeat = false;

  // Whether a heat stage (W) is wired and allowed at all.
  bool heatEnabled = false;

  // Freeze protection: with heat installed, heat whenever the room drops to
  // freezeC, in any mode (even Off), until it is freezeC + 1 C again.
  bool freezeProtect = true;
  float freezeC = 7.2f;  // 45 F

  // Raise an alert (not a shutdown) when one heat/cool call has run this long
  // without reaching the setpoint. 0 disables.
  uint32_t longRunAlertMs = 120UL * 60UL * 1000UL;

  // Sensor fault detection: no valid reading for this long, or a reading
  // outside [minValidC, maxValidC], shuts the equipment off.
  uint32_t maxSensorAgeMs = 30UL * 1000UL;
  float minValidC = -5.0f;
  float maxValidC = 50.0f;
};

class Controller {
 public:
  explicit Controller(const Settings& s = Settings());

  void setMode(Mode m);
  Mode mode() const { return mode_; }

  // Fan "On" (continuous) vs "Auto" (only with a heat/cool call).
  void setFanAlwaysOn(bool on) { fanAlwaysOn_ = on; }
  bool fanAlwaysOn() const { return fanAlwaysOn_; }

  // Replace tuning (hysteresis, lockouts, deadband, ...) at runtime without
  // losing the current call or timers. Setpoints in `s` are applied too.
  void applySettings(const Settings& s);

  // Setpoints are clamped so heat <= cool - autoDeadband.
  void setCoolSetpoint(float c);
  void setHeatSetpoint(float c);
  float coolSetpoint() const { return s_.coolSetpointC; }
  float heatSetpoint() const { return s_.heatSetpointC; }

  // Feed a fresh temperature reading (degrees C). Out-of-range values are
  // treated as a sensor fault.
  void updateTemperature(float c, uint32_t nowMs);
  // Forget the last reading (shows "--" and faults until a new one arrives).
  void clearReading() { haveReading_ = false; }

  // Run the control step. Call often (e.g. every loop or once per second).
  Outputs tick(uint32_t nowMs);

  bool sensorFault() const { return fault_; }
  bool freezeProtecting() const { return freezing_; }
  bool longRunAlert() const { return longRun_; }
  bool hasReading() const { return haveReading_; }
  float temperature() const { return tempC_; }
  Call call() const { return call_; }
  Outputs outputs() const { return out_; }

  // Milliseconds left before the compressor may start again (0 = free).
  uint32_t lockoutRemainingMs(uint32_t nowMs) const;

  // Testing only: end the compressor minimum-off wait now. Does nothing while
  // a call is running.
  void clearLockout(uint32_t nowMs);

  const Settings& settings() const { return s_; }

  static const char* modeName(Mode m);
  static const char* callName(Call c);

 private:
  Call desiredCall(bool freezeWant) const;
  bool minOffSatisfied(Call target, uint32_t nowMs) const;
  void enforceSetpointOrder(bool coolChanged);

  Settings s_;
  Mode mode_ = Mode::Off;  // Safe default: do nothing until told to.
  bool fanAlwaysOn_ = false;
  Call call_ = Call::None;
  Call lastCall_ = Call::None;
  Outputs out_;

  bool started_ = false;
  bool haveReading_ = false;
  bool fault_ = true;  // Faulted until the first good reading arrives.
  bool freezing_ = false;
  bool longRun_ = false;
  float tempC_ = 0.0f;
  uint32_t lastReadingMs_ = 0;
  uint32_t callStartMs_ = 0;
  uint32_t callEndMs_ = 0;
};

// Temperatures are only ever set in half-degree steps of the display unit
// (68.0, 68.5 F or 20.0, 20.5 C). Values are stored in Celsius, so these
// round a Celsius value to the nearest .0/.5 in the given unit.
float snapC(float c, bool unitsF);
// Same for a temperature difference (deadband, swing, offset).
float snapDeltaC(float d, bool unitsF);

}  // namespace thermo

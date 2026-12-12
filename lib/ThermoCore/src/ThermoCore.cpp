#include "ThermoCore.h"

namespace thermo {

Controller::Controller(const Settings& s) : s_(s) {
  enforceSetpointOrder(true);
}

void Controller::setMode(Mode m) {
  if (m == Mode::Heat && !s_.heatEnabled) m = Mode::Off;
  mode_ = m;
}

void Controller::applySettings(const Settings& s) {
  s_ = s;
  enforceSetpointOrder(true);
  if (!s_.heatEnabled && (mode_ == Mode::Heat)) mode_ = Mode::Off;
}

void Controller::setCoolSetpoint(float c) {
  s_.coolSetpointC = c;
  enforceSetpointOrder(true);
}

void Controller::setHeatSetpoint(float c) {
  s_.heatSetpointC = c;
  enforceSetpointOrder(false);
}

void Controller::enforceSetpointOrder(bool coolChanged) {
  const float db = s_.autoDeadbandC;
  if (s_.heatSetpointC > s_.coolSetpointC - db) {
    if (coolChanged) {
      s_.heatSetpointC = s_.coolSetpointC - db;
    } else {
      s_.coolSetpointC = s_.heatSetpointC + db;
    }
  }
}

void Controller::updateTemperature(float c, uint32_t nowMs) {
  // NaN check without <cmath>: NaN never equals itself.
  if (c != c) return;
  tempC_ = c;
  lastReadingMs_ = nowMs;
  haveReading_ = true;
}

Call Controller::desiredCall(bool freezeWant) const {
  const float t = tempC_;
  const float h = s_.hysteresisC;

  bool wantCool = false;
  if (mode_ == Mode::Cool || mode_ == Mode::Auto) {
    wantCool = (call_ == Call::Cool) ? (t > s_.coolSetpointC - h)
                                     : (t >= s_.coolSetpointC + h);
  }
  bool wantHeat = false;
  if (s_.heatEnabled && (mode_ == Mode::Heat || mode_ == Mode::Auto)) {
    wantHeat = (call_ == Call::Heat) ? (t < s_.heatSetpointC + h)
                                     : (t <= s_.heatSetpointC - h);
  }
  if (wantCool) return Call::Cool;  // Deadband makes both true impossible.
  if (wantHeat || freezeWant) return Call::Heat;
  return Call::None;
}

bool Controller::minOffSatisfied(Call target, uint32_t nowMs) const {
  if (target == Call::Heat && !s_.lockoutAppliesToHeat) return true;
  return (uint32_t)(nowMs - callEndMs_) >= s_.minOffMs;
}

uint32_t Controller::lockoutRemainingMs(uint32_t nowMs) const {
  if (!started_) return s_.minOffMs;
  if (call_ != Call::None) return 0;
  const uint32_t elapsed = nowMs - callEndMs_;
  return elapsed >= s_.minOffMs ? 0 : s_.minOffMs - elapsed;
}

void Controller::clearLockout(uint32_t nowMs) {
  if (call_ != Call::None) return;
  started_ = true;
  callEndMs_ = nowMs - s_.minOffMs;
}

static float roundHalf(float x) {
  const float r = x * 2.0f;
  // Round half away from zero without <cmath>.
  const long n = (long)(r < 0 ? r - 0.5f : r + 0.5f);
  return (float)n / 2.0f;
}

float snapC(float c, bool unitsF) {
  if (c != c) return c;
  if (!unitsF) return roundHalf(c);
  const float f = roundHalf(c * 9.0f / 5.0f + 32.0f);
  return (f - 32.0f) * 5.0f / 9.0f;
}

float snapDeltaC(float d, bool unitsF) {
  if (d != d) return d;
  if (!unitsF) return roundHalf(d);
  return roundHalf(d * 9.0f / 5.0f) * 5.0f / 9.0f;
}

Outputs Controller::tick(uint32_t nowMs) {
  if (!started_) {
    // Treat boot as "compressor just stopped" so the minimum off time is
    // honoured after any power loss or reset.
    started_ = true;
    callEndMs_ = nowMs;
  }

  fault_ = !haveReading_ ||
           (uint32_t)(nowMs - lastReadingMs_) > s_.maxSensorAgeMs ||
           tempC_ < s_.minValidC || tempC_ > s_.maxValidC;

  const bool freezeWant =
      !fault_ && s_.heatEnabled && s_.freezeProtect &&
      (call_ == Call::Heat ? tempC_ < s_.freezeC + 1.0f : tempC_ <= s_.freezeC);
  const Call desired = fault_ ? Call::None : desiredCall(freezeWant);

  if (call_ != Call::None && desired != call_) {
    const bool modeStillAllows =
        (call_ == Call::Cool && (mode_ == Mode::Cool || mode_ == Mode::Auto)) ||
        (call_ == Call::Heat && (mode_ == Mode::Heat || mode_ == Mode::Auto || freezeWant));
    // A fault or a mode change stops immediately. Reaching the setpoint only
    // stops once the minimum run time has elapsed.
    const bool forced = fault_ || !modeStillAllows;
    if (forced || (uint32_t)(nowMs - callStartMs_) >= s_.minOnMs) {
      lastCall_ = call_;
      call_ = Call::None;
      callEndMs_ = nowMs;
    }
  }

  if (call_ == Call::None && desired != Call::None &&
      minOffSatisfied(desired, nowMs)) {
    call_ = desired;
    callStartMs_ = nowMs;
  }

  freezing_ = freezeWant && call_ == Call::Heat && mode_ != Mode::Heat && mode_ != Mode::Auto;
  longRun_ = call_ != Call::None && s_.longRunAlertMs > 0 &&
             (uint32_t)(nowMs - callStartMs_) >= s_.longRunAlertMs;

  Outputs o;
  o.y = (call_ == Call::Cool);
  o.w = (call_ == Call::Heat) && s_.heatEnabled;
  const bool overrun = !fault_ && call_ == Call::None &&
                       (lastCall_ == Call::Cool ||
                        (lastCall_ == Call::Heat && s_.fanWithHeat)) &&
                       s_.fanOverrunMs > 0 &&
                       (uint32_t)(nowMs - callEndMs_) < s_.fanOverrunMs;
  o.g = o.y || (o.w && s_.fanWithHeat) || mode_ == Mode::FanOnly || overrun ||
        (fanAlwaysOn_ && mode_ != Mode::Off);

  // A sensor fault turns off every output that depends on the room
  // temperature, including a fan that is merely set to "on" in heat/cool/auto.
  // Fan-only mode is an explicit request that needs no sensor, so it stays.
  if (fault_ && mode_ != Mode::FanOnly) o.g = false;

  // Hard interlock: never call heat and cool at the same time.
  if (o.y && o.w) {
    o.y = o.w = false;
  }
  out_ = o;
  return o;
}

const char* Controller::modeName(Mode m) {
  switch (m) {
    case Mode::Off: return "off";
    case Mode::Cool: return "cool";
    case Mode::Heat: return "heat";
    case Mode::Auto: return "auto";
    case Mode::FanOnly: return "fan";
  }
  return "?";
}

const char* Controller::callName(Call c) {
  switch (c) {
    case Call::None: return "idle";
    case Call::Cool: return "cooling";
    case Call::Heat: return "heating";
  }
  return "?";
}

}  // namespace thermo

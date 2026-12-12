// Host-side tests for the control logic: `pio test -e native`
#include <unity.h>

#include "AutoBrightness.h"
#include "ThermoCore.h"

using namespace thermo;

static const uint32_t MIN = 60UL * 1000UL;

static Settings coolOnly() {
  Settings s;
  s.coolSetpointC = 24.0f;
  s.heatSetpointC = 20.0f;
  s.hysteresisC = 0.5f;
  s.minOffMs = 5 * MIN;
  s.minOnMs = 3 * MIN;
  s.fanOverrunMs = 1 * MIN;
  s.maxSensorAgeMs = 30 * 1000;
  return s;
}

void setUp() {}
void tearDown() {}

void test_boots_off_with_everything_open() {
  Controller c(coolOnly());
  Outputs o = c.tick(0);
  TEST_ASSERT_FALSE(o.y);
  TEST_ASSERT_FALSE(o.g);
  TEST_ASSERT_FALSE(o.w);
  TEST_ASSERT_TRUE(c.sensorFault());  // no reading yet
  TEST_ASSERT_EQUAL(Mode::Off, c.mode());
}

void test_boot_lockout_then_cools() {
  Controller c(coolOnly());
  c.setMode(Mode::Cool);
  c.updateTemperature(27.0f, 0);
  TEST_ASSERT_FALSE(c.tick(0).y);  // boot counts as "just stopped"
  for (uint32_t t = 0; t < 5 * MIN; t += 1000) {
    c.updateTemperature(27.0f, t);
    TEST_ASSERT_FALSE(c.tick(t).y);
  }
  c.updateTemperature(27.0f, 5 * MIN);
  Outputs o = c.tick(5 * MIN);
  TEST_ASSERT_TRUE(o.y);
  TEST_ASSERT_TRUE(o.g);
  TEST_ASSERT_FALSE(o.w);
}

static Controller runningCooler(uint32_t& t) {
  Controller c(coolOnly());
  c.setMode(Mode::Cool);
  t = 5 * MIN;
  c.tick(0);
  c.updateTemperature(26.0f, t);
  c.tick(t);
  TEST_ASSERT_TRUE(c.outputs().y);
  return c;
}

void test_hysteresis_band() {
  Controller c(coolOnly());
  c.setMode(Mode::Cool);
  uint32_t t = 10 * MIN;
  c.tick(0);
  c.updateTemperature(24.4f, t);  // below setpoint + 0.5: no start
  TEST_ASSERT_FALSE(c.tick(t).y);
  c.updateTemperature(24.5f, t);  // at setpoint + 0.5: start
  TEST_ASSERT_TRUE(c.tick(t).y);
  t += 10 * MIN;
  c.updateTemperature(23.6f, t);  // still above setpoint - 0.5: keep running
  TEST_ASSERT_TRUE(c.tick(t).y);
  c.updateTemperature(23.5f, t);  // reached setpoint - 0.5: stop
  TEST_ASSERT_FALSE(c.tick(t).y);
}

void test_min_on_time() {
  uint32_t t;
  Controller c = runningCooler(t);
  const uint32_t start = t;
  t += MIN;
  c.updateTemperature(20.0f, t);  // satisfied quickly
  TEST_ASSERT_TRUE(c.tick(t).y);  // but must run 3 min
  t = start + 3 * MIN;
  c.updateTemperature(20.0f, t);
  TEST_ASSERT_FALSE(c.tick(t).y);
}

void test_min_off_time_after_cycle() {
  uint32_t t;
  Controller c = runningCooler(t);
  t += 3 * MIN;
  c.updateTemperature(20.0f, t);
  c.tick(t);
  const uint32_t stop = t;
  c.updateTemperature(30.0f, stop + MIN);
  TEST_ASSERT_FALSE(c.tick(stop + MIN).y);
  c.updateTemperature(30.0f, stop + 5 * MIN - 1);
  TEST_ASSERT_FALSE(c.tick(stop + 5 * MIN - 1).y);
  c.updateTemperature(30.0f, stop + 5 * MIN);
  TEST_ASSERT_TRUE(c.tick(stop + 5 * MIN).y);
}

void test_fan_overrun() {
  uint32_t t;
  Controller c = runningCooler(t);
  t += 3 * MIN;
  c.updateTemperature(20.0f, t);
  Outputs o = c.tick(t);
  TEST_ASSERT_FALSE(o.y);
  TEST_ASSERT_TRUE(o.g);  // overrun
  c.updateTemperature(20.0f, t + MIN);
  TEST_ASSERT_FALSE(c.tick(t + MIN).g);
}

void test_mode_off_stops_immediately() {
  uint32_t t;
  Controller c = runningCooler(t);
  c.setMode(Mode::Off);
  t += 1000;  // well inside min on time
  c.updateTemperature(26.0f, t);
  TEST_ASSERT_FALSE(c.tick(t).y);
}

void test_stale_sensor_shuts_off() {
  uint32_t t;
  Controller c = runningCooler(t);
  const uint32_t last = t;
  TEST_ASSERT_TRUE(c.tick(last + 30 * 1000).y);  // exactly at limit: ok
  Outputs o = c.tick(last + 30 * 1000 + 1);
  TEST_ASSERT_TRUE(c.sensorFault());
  TEST_ASSERT_FALSE(o.y);
  TEST_ASSERT_FALSE(o.g);  // no overrun on fault
}

void test_fault_turns_fan_off_too() {
  uint32_t t;
  Controller c = runningCooler(t);
  c.setFanAlwaysOn(true);
  TEST_ASSERT_TRUE(c.tick(t).g);
  const Outputs o = c.tick(t + 30 * 1000 + 1);
  TEST_ASSERT_TRUE(c.sensorFault());
  TEST_ASSERT_FALSE(o.y);
  TEST_ASSERT_FALSE(o.w);
  TEST_ASSERT_FALSE(o.g);
  c.setMode(Mode::FanOnly);  // explicit fan-only needs no sensor
  TEST_ASSERT_TRUE(c.tick(t + 31 * 1000).g);
}

void test_out_of_range_reading_is_fault() {
  uint32_t t;
  Controller c = runningCooler(t);
  c.updateTemperature(85.0f, t + 1000);  // classic DS18B20 power-on value
  TEST_ASSERT_FALSE(c.tick(t + 1000).y);
  TEST_ASSERT_TRUE(c.sensorFault());
  c.updateTemperature(-127.0f, t + 2000);  // disconnected value
  c.tick(t + 2000);
  TEST_ASSERT_TRUE(c.sensorFault());
}

void test_heat_disabled_by_default() {
  Controller c(coolOnly());
  c.setMode(Mode::Heat);
  TEST_ASSERT_EQUAL(Mode::Off, c.mode());
  c.setMode(Mode::Auto);
  c.updateTemperature(10.0f, 10 * MIN);
  c.tick(0);
  TEST_ASSERT_FALSE(c.tick(10 * MIN).w);
}

void test_auto_mode_heat_and_cool_never_together() {
  Settings s = coolOnly();
  s.heatEnabled = true;
  Controller c(s);
  c.setMode(Mode::Auto);
  c.tick(0);
  uint32_t t = 10 * MIN;
  c.updateTemperature(18.0f, t);
  Outputs o = c.tick(t);
  TEST_ASSERT_TRUE(o.w);
  TEST_ASSERT_FALSE(o.y);
  TEST_ASSERT_FALSE(o.g);  // furnace runs its own blower
  // Temperature swings hot: heat ends after min on, then cool waits for lockout.
  t += 3 * MIN;
  c.updateTemperature(30.0f, t);
  o = c.tick(t);
  TEST_ASSERT_FALSE(o.w);
  TEST_ASSERT_FALSE(o.y);
  t += 5 * MIN;
  c.updateTemperature(30.0f, t);
  o = c.tick(t);
  TEST_ASSERT_TRUE(o.y);
  TEST_ASSERT_FALSE(o.w);
}

void test_electric_heat_runs_fan_with_overrun() {
  Settings s = coolOnly();
  s.heatEnabled = true;
  s.fanWithHeat = true;
  Controller c(s);
  c.setMode(Mode::Heat);
  c.tick(0);
  uint32_t t = MIN;  // heat is not compressor-locked
  c.updateTemperature(18.0f, t);
  Outputs o = c.tick(t);
  TEST_ASSERT_TRUE(o.w);
  TEST_ASSERT_TRUE(o.g);
  TEST_ASSERT_FALSE(o.y);
  t += 3 * MIN;
  c.updateTemperature(21.0f, t);
  o = c.tick(t);
  TEST_ASSERT_FALSE(o.w);
  TEST_ASSERT_TRUE(o.g);  // overrun clears heat off the strips
  c.updateTemperature(21.0f, t + MIN);
  TEST_ASSERT_FALSE(c.tick(t + MIN).g);
}

void test_setpoint_deadband_enforced() {
  Settings s = coolOnly();
  s.heatEnabled = true;
  Controller c(s);
  c.setHeatSetpoint(24.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 25.5f, c.coolSetpoint());
  c.setCoolSetpoint(21.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 19.5f, c.heatSetpoint());
}

void test_fan_only_mode() {
  Controller c(coolOnly());
  c.setMode(Mode::FanOnly);
  Outputs o = c.tick(0);  // works even with no sensor
  TEST_ASSERT_TRUE(o.g);
  TEST_ASSERT_FALSE(o.y);
}

void test_fan_always_on() {
  Controller c(coolOnly());
  c.setMode(Mode::Cool);
  c.setFanAlwaysOn(true);
  c.updateTemperature(22.0f, 10 * MIN);  // satisfied: no cooling
  c.tick(0);
  Outputs o = c.tick(10 * MIN);
  TEST_ASSERT_TRUE(o.g);
  TEST_ASSERT_FALSE(o.y);
  c.setMode(Mode::Off);  // system off also stops a continuous fan
  TEST_ASSERT_FALSE(c.tick(10 * MIN).g);
}

void test_apply_settings_keeps_running_call() {
  uint32_t t;
  Controller c = runningCooler(t);
  Settings s = c.settings();
  s.hysteresisC = 1.0f;
  s.minOnMs = 10 * MIN;
  c.applySettings(s);
  c.updateTemperature(20.0f, t + 5 * MIN);
  TEST_ASSERT_TRUE(c.tick(t + 5 * MIN).y);  // new 10 min run time applies
  TEST_ASSERT_EQUAL(Call::Cool, c.call());
}

void test_freeze_protection_heats_in_off_mode() {
  Settings s = coolOnly();
  s.heatEnabled = true;
  Controller c(s);  // mode Off
  c.tick(0);
  uint32_t t = MIN;
  c.updateTemperature(8.0f, t);  // 46 F: fine
  TEST_ASSERT_FALSE(c.tick(t).w);
  c.updateTemperature(7.0f, t);  // below 45 F
  TEST_ASSERT_TRUE(c.tick(t).w);
  TEST_ASSERT_TRUE(c.freezeProtecting());
  t += 5 * MIN;
  c.updateTemperature(7.9f, t);  // not yet 1 C above
  TEST_ASSERT_TRUE(c.tick(t).w);
  c.updateTemperature(8.3f, t);
  TEST_ASSERT_FALSE(c.tick(t).w);
}

void test_no_freeze_protection_without_heat() {
  Controller c(coolOnly());
  c.tick(0);
  c.updateTemperature(2.0f, MIN);
  TEST_ASSERT_FALSE(c.tick(MIN).w);
}

void test_long_run_alert() {
  uint32_t t;
  Controller c = runningCooler(t);
  const uint32_t start = t;
  c.updateTemperature(26.0f, start + 119 * MIN);
  c.tick(start + 119 * MIN);
  TEST_ASSERT_FALSE(c.longRunAlert());
  c.updateTemperature(26.0f, start + 120 * MIN);
  c.tick(start + 120 * MIN);
  TEST_ASSERT_TRUE(c.longRunAlert());
  TEST_ASSERT_TRUE(c.outputs().y);  // alert only, keeps running
  c.updateTemperature(20.0f, start + 121 * MIN);
  c.tick(start + 121 * MIN);
  TEST_ASSERT_FALSE(c.longRunAlert());
}

void test_millis_wraparound() {
  Controller c(coolOnly());
  c.setMode(Mode::Cool);
  const uint32_t boot = 0xFFFFFFFFUL - 2 * MIN;  // wraps during lockout
  c.tick(boot);
  uint32_t t = boot + 4 * MIN;  // wrapped
  c.updateTemperature(27.0f, t);
  TEST_ASSERT_FALSE(c.tick(t).y);
  t = boot + 5 * MIN;
  c.updateTemperature(27.0f, t);
  TEST_ASSERT_TRUE(c.tick(t).y);
}

void test_clear_lockout_allows_start() {
  Controller c(coolOnly());
  c.setMode(Mode::Cool);
  c.updateTemperature(27.0f, 1000);
  TEST_ASSERT_FALSE(c.tick(1000).y);  // boot lockout
  c.clearLockout(2000);
  TEST_ASSERT_EQUAL_UINT32(0, c.lockoutRemainingMs(2000));
  c.updateTemperature(27.0f, 2000);
  TEST_ASSERT_TRUE(c.tick(2000).y);
}

static float toF(float c) { return c * 9.0f / 5.0f + 32.0f; }

void test_snap_half_degrees() {
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 76.0f, toF(snapC(24.5f, true)));   // 76.1 F
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 62.5f, toF(snapC(17.0f, true)));   // 62.6 F
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 68.0f, toF(snapC(20.0f, true)));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 20.5f, snapC(20.6f, false));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 21.0f, snapC(20.8f, false));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, snapDeltaC(2.78f, true) * 1.8f);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, -1.5f, snapDeltaC(-1.6f, false));
  // Already on a half degree: unchanged after a round trip.
  const float c = snapC(24.7f, true);
  TEST_ASSERT_FLOAT_WITHIN(0.0001f, c, snapC(c, true));
}


// --- Auto-brightness curve ---------------------------------------------------
void test_ab_endpoints_and_range() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 10, autobright::curve(0, 10, 90, 50));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 90, autobright::curve(100, 10, 90, 50));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 90, autobright::curve(250, 10, 90, 50));  // clamped
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 10, autobright::curve(-5, 10, 90, 50));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 40, autobright::curve(70, 40, 20, 50));   // max < min -> min
}
void test_ab_monotonic() {
  for (int sens = 0; sens <= 100; sens += 25) {
    float prev = -1;
    for (int s = 0; s <= 100; s++) {
      const float v = autobright::curve((float)s, 5, 100, sens);
      TEST_ASSERT_TRUE(v >= prev);
      prev = v;
    }
  }
}
void test_ab_sensitivity_brightens_dim_room() {
  const float low = autobright::curve(30, 5, 100, 20);
  const float mid = autobright::curve(30, 5, 100, 50);
  const float high = autobright::curve(30, 5, 100, 80);
  TEST_ASSERT_TRUE(low < mid);
  TEST_ASSERT_TRUE(mid < high);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 5 + 95 * 0.3f, mid);  // 50 = linear
}
void test_ab_room_vs_flashlight() {  // Don's readings: ~30 % room, ~85 % flashlight
  const float room = autobright::curve(30, 10, 100, 60);
  const float torch = autobright::curve(85, 10, 100, 60);
  TEST_ASSERT_TRUE(torch - room > 30);
  TEST_ASSERT_TRUE(room > 10 && torch < 100);
}
void test_ab_hysteresis_ignores_small_noise() {
  autobright::State st;
  for (int i = 0; i < 200; i++) autobright::update(st, 30, 5, 100, 50);
  const float settled = st.shown;
  for (int i = 0; i < 400; i++) autobright::update(st, i % 2 ? 31.0f : 29.0f, 5, 100, 50);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, settled, st.shown);
}
void test_ab_fade_is_gradual_and_converges() {
  autobright::State st;
  for (int i = 0; i < 200; i++) autobright::update(st, 20, 5, 100, 50);
  float prev = st.shown;
  float maxStep = 0;
  for (int i = 0; i < 600; i++) {
    const float v = autobright::update(st, 90, 5, 100, 50);
    TEST_ASSERT_TRUE(v >= prev);
    if (v - prev > maxStep) maxStep = v - prev;
    prev = v;
  }
  TEST_ASSERT_TRUE(maxStep < 4.0f);  // never jumps
  TEST_ASSERT_FLOAT_WITHIN(autobright::DEADBAND_PCT, autobright::curve(90, 5, 100, 50), prev);
}
void test_ab_respects_new_limits() {
  autobright::State st;
  for (int i = 0; i < 100; i++) autobright::update(st, 100, 5, 100, 50);
  for (int i = 0; i < 400; i++) autobright::update(st, 100, 5, 60, 50);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 60, st.shown);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_boots_off_with_everything_open);
  RUN_TEST(test_boot_lockout_then_cools);
  RUN_TEST(test_hysteresis_band);
  RUN_TEST(test_min_on_time);
  RUN_TEST(test_min_off_time_after_cycle);
  RUN_TEST(test_fan_overrun);
  RUN_TEST(test_mode_off_stops_immediately);
  RUN_TEST(test_stale_sensor_shuts_off);
  RUN_TEST(test_fault_turns_fan_off_too);
  RUN_TEST(test_out_of_range_reading_is_fault);
  RUN_TEST(test_heat_disabled_by_default);
  RUN_TEST(test_auto_mode_heat_and_cool_never_together);
  RUN_TEST(test_electric_heat_runs_fan_with_overrun);
  RUN_TEST(test_setpoint_deadband_enforced);
  RUN_TEST(test_fan_only_mode);
  RUN_TEST(test_fan_always_on);
  RUN_TEST(test_apply_settings_keeps_running_call);
  RUN_TEST(test_freeze_protection_heats_in_off_mode);
  RUN_TEST(test_no_freeze_protection_without_heat);
  RUN_TEST(test_long_run_alert);
  RUN_TEST(test_millis_wraparound);
  RUN_TEST(test_clear_lockout_allows_start);
  RUN_TEST(test_snap_half_degrees);
  RUN_TEST(test_ab_endpoints_and_range);
  RUN_TEST(test_ab_monotonic);
  RUN_TEST(test_ab_sensitivity_brightens_dim_room);
  RUN_TEST(test_ab_room_vs_flashlight);
  RUN_TEST(test_ab_hysteresis_ignores_small_noise);
  RUN_TEST(test_ab_fade_is_gradual_and_converges);
  RUN_TEST(test_ab_respects_new_limits);
  return UNITY_END();
}

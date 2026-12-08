#include "backlight.h"

#include <time.h>

#include "board.h"
#include "config.h"

namespace backlight {
namespace {

uint8_t current = 100;
float smoothed = 100.0f;
int ambient = -1;
float ambientFiltered = -1.0f;
uint32_t lastUpdate = 0;
uint32_t wakeUntil = 0;
uint8_t cap = 0;  // 0 = no cap
constexpr uint32_t LEDC_FREQ = 5000;
constexpr uint8_t LEDC_BITS = 10;

bool inDay(int minute, int dayStart, int nightStart) {
  if (dayStart == nightStart) return true;
  if (dayStart < nightStart) return minute >= dayStart && minute < nightStart;
  return minute >= dayStart || minute < nightStart;  // day wraps midnight
}

int blPin = -1, lightPin = -1;

void write(uint8_t pct) {
  if (blPin < 0) return;
  const uint32_t maxDuty = (1u << LEDC_BITS) - 1;
  uint32_t duty = (uint32_t)pct * maxDuty / 100;
  if (BACKLIGHT_ACTIVE_LOW) duty = maxDuty - duty;
  ledcWrite(blPin, duty);
}

}  // namespace

uint8_t target(const AppConfig& cfg, bool timeValid, int minuteOfDay, int ambientPct) {
  int t;
  if (cfg.lightSensor && ambientPct >= 0) {
    t = ambientPct + cfg.lightOffsetPct;
  } else if (timeValid) {
    t = inDay(minuteOfDay, cfg.dayStartMin, cfg.nightStartMin) ? cfg.dayBrightness
                                                               : cfg.nightBrightness;
  } else {
    t = cfg.dayBrightness;  // clock not set yet
  }
  if (t < cfg.minBrightness) t = cfg.minBrightness;
  if (t > 100) t = 100;
  return (uint8_t)t;
}

void begin() {
  blPin = board::get().backlight;
  lightPin = board::get().lightSensor;
  if (blPin >= 0) {
    ledcAttach(blPin, LEDC_FREQ, LEDC_BITS);
    write(100);
  }
  if (lightPin >= 0) {
    analogReadResolution(12);
    pinMode(lightPin, INPUT);
  }
}

void setCap(uint8_t pct) { cap = pct; }

void wake(uint32_t forMs) { wakeUntil = forMs ? millis() + forMs : 0; }

void loop(uint32_t now, const AppConfig& cfg, bool timeValid) {
  if (now - lastUpdate < 200) return;
  lastUpdate = now;

  if (lightPin >= 0) {
    // Photoresistor divider: more light = higher voltage. Low-pass filter so
    // the screen doesn't flicker with shadows.
    const float raw = analogRead(lightPin) * 100.0f / 4095.0f;
    ambientFiltered = ambientFiltered < 0 ? raw : ambientFiltered * 0.9f + raw * 0.1f;
    ambient = (int)(ambientFiltered + 0.5f);
  }

  int minute = 0;
  if (timeValid) {
    struct tm tmv;
    if (getLocalTime(&tmv, 0)) minute = tmv.tm_hour * 60 + tmv.tm_min;
  }
  uint8_t want = target(cfg, timeValid, minute, ambient);
  if (wakeUntil && (int32_t)(wakeUntil - now) > 0) want = 100;
  if (cap && want > cap) want = cap;

  // Fade towards the target (~1.5 s to settle).
  smoothed += (want - smoothed) * 0.25f;
  const uint8_t out = (uint8_t)(smoothed + 0.5f);
  if (out != current) {
    current = out;
    write(current);
  }
}

uint8_t level() { return current; }
int ambientPercent() { return ambient; }

}  // namespace backlight

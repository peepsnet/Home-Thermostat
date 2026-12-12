// Ambient light -> backlight mapping. Header-only and free of Arduino
// dependencies so it can be unit tested on the host (`pio test -e native`).
#pragma once

#include <math.h>
#include <stdint.h>

namespace autobright {

// Map a light sensor reading (0-100 %) to a backlight % between minPct and maxPct.
// Gamma curve: out = min + (max-min) * (sensor/100)^g, with g = 2^((50-sensitivity)/25).
// sensitivity 50 -> linear, higher -> brighter in dim rooms (g<1), lower -> needs more light (g>1).
inline float curve(float sensorPct, int minPct, int maxPct, int sensitivity) {
  if (maxPct < minPct) maxPct = minPct;
  if (sensitivity < 0) sensitivity = 0;
  if (sensitivity > 100) sensitivity = 100;
  float x = sensorPct / 100.0f;
  if (x < 0) x = 0;
  if (x > 1) x = 1;
  const float g = powf(2.0f, (50 - sensitivity) / 25.0f);
  return minPct + (maxPct - minPct) * powf(x, g);
}

// Smoothing + hysteresis. Call update() at a fixed rate (e.g. every 200 ms).
struct State {
  float avg = -1;       // averaged sensor reading, -1 = no data yet
  float held = -1;      // target % currently held (changes only past the deadband)
  float shown = -1;     // faded output %
};

constexpr float AVG_ALPHA = 0.08f;     // ~2.5 s time constant at 5 Hz
constexpr float DEADBAND_PCT = 3.0f;   // ignore target changes smaller than this
constexpr float FADE_RATE = 0.05f;     // fraction of remaining gap closed per tick (~4 s to settle)
constexpr float FADE_MIN_STEP = 0.4f;  // so the tail of the fade finishes

// Returns the output % (0-100). `fast` skips the slow fade (touch wake etc).
inline float update(State& st, float sensorPct, int minPct, int maxPct, int sensitivity) {
  st.avg = st.avg < 0 ? sensorPct : st.avg * (1 - AVG_ALPHA) + sensorPct * AVG_ALPHA;
  const float want = curve(st.avg, minPct, maxPct, sensitivity);
  const bool atLimit = want <= minPct + 0.01f || want >= maxPct - 0.01f;
  if (st.held < 0 || fabsf(want - st.held) >= DEADBAND_PCT || (atLimit && want != st.held && fabsf(want - st.held) >= 1.0f))
    st.held = want;
  if (st.held < minPct) st.held = minPct;  // settings changed: stay inside the new range
  if (st.held > maxPct) st.held = maxPct;
  if (st.shown < 0) st.shown = st.held;
  float d = st.held - st.shown;
  float step = d * FADE_RATE;
  if (fabsf(step) < FADE_MIN_STEP) step = d > 0 ? FADE_MIN_STEP : -FADE_MIN_STEP;
  if (fabsf(step) >= fabsf(d)) st.shown = st.held;
  else st.shown += step;
  return st.shown;
}

}  // namespace autobright

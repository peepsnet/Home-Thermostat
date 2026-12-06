#include "stats.h"

#include <Preferences.h>
#include <math.h>
#include <time.h>

namespace stats {
namespace {

constexpr size_t DAYS = 14;
constexpr size_t SAMPLES = 288;  // 24 h at 5 min
constexpr uint32_t SAMPLE_MS = 5UL * 60UL * 1000UL;
constexpr uint32_t SAVE_MS = 15UL * 60UL * 1000UL;

struct Day {
  uint32_t key;  // YYYYMMDD, 0 = unused
  uint16_t coolMin, heatMin, fanMin;
};

struct Packed {  // compact history sample
  int16_t temp10, rh10, heat10, cool10;
  uint8_t flags;  // bit0 Y, bit1 G, bit2 W
};

Preferences prefs;
Day days[DAYS];
Packed ring[SAMPLES];
size_t ringHead = 0, ringCount = 0;
uint32_t lastSample = 0, lastSave = 0, lastTick = 0;
uint32_t filterSec = 0;
// Sub-minute accumulators (ms) so short cycles still count.
uint32_t accCool = 0, accHeat = 0, accFan = 0, accFilter = 0;
bool started = false;

int16_t pack(float v) { return isnan(v) ? INT16_MIN : (int16_t)lroundf(v * 10.0f); }

uint32_t todayKey(bool timeValid) {
  if (!timeValid) return 0;
  struct tm tmv;
  if (!getLocalTime(&tmv, 0)) return 0;
  return (tmv.tm_year + 1900) * 10000 + (tmv.tm_mon + 1) * 100 + tmv.tm_mday;
}

Day* dayFor(uint32_t key) {
  if (key == 0) return nullptr;  // clock not set: don't book to a day yet
  if (days[0].key == key) return &days[0];
  // New day: shift history down.
  memmove(&days[1], &days[0], sizeof(Day) * (DAYS - 1));
  days[0] = {key, 0, 0, 0};
  return &days[0];
}

void addMinutes(uint32_t& acc, uint16_t* dst) {
  while (acc >= 60000) {
    acc -= 60000;
    if (dst && *dst < 1440) (*dst)++;
  }
}

}  // namespace

void begin() {
  prefs.begin("stats", false);
  memset(days, 0, sizeof days);
  if (prefs.isKey("days") && prefs.getBytesLength("days") == sizeof days) prefs.getBytes("days", days, sizeof days);
  filterSec = prefs.getULong("filter", 0);
}

void save() {
  prefs.putBytes("days", days, sizeof days);
  prefs.putULong("filter", filterSec);
}

void loop(uint32_t now, bool y, bool g, bool w, const Sample& s, bool timeValid) {
  if (!started) {
    started = true;
    lastTick = now;
    lastSample = now - SAMPLE_MS + 30000;  // first sample 30 s after boot
    lastSave = now;
  }
  const uint32_t dt = now - lastTick;
  if (dt < 1000) return;
  lastTick = now;

  Day* d = dayFor(todayKey(timeValid));
  if (y) accCool += dt;
  if (w) accHeat += dt;
  if (g) {
    accFan += dt;
    accFilter += dt;
  }
  addMinutes(accCool, d ? &d->coolMin : nullptr);
  addMinutes(accHeat, d ? &d->heatMin : nullptr);
  addMinutes(accFan, d ? &d->fanMin : nullptr);
  while (accFilter >= 1000) {
    accFilter -= 1000;
    filterSec++;
  }

  if (now - lastSample >= SAMPLE_MS) {
    lastSample = now;
    Packed p{pack(s.tempC), pack(s.humidity), pack(s.heatC), pack(s.coolC),
             (uint8_t)((s.y ? 1 : 0) | (s.g ? 2 : 0) | (s.w ? 4 : 0))};
    ring[ringHead] = p;
    ringHead = (ringHead + 1) % SAMPLES;
    if (ringCount < SAMPLES) ringCount++;
  }
  if (now - lastSave >= SAVE_MS) {
    lastSave = now;
    save();
  }
}

float filterHoursUsed() { return filterSec / 3600.0f; }
bool filterDue(uint16_t limit) { return limit > 0 && filterHoursUsed() >= limit; }

void resetFilter() {
  filterSec = 0;
  accFilter = 0;
  save();
}

void historyJson(JsonObject o) {
  o["intervalMin"] = SAMPLE_MS / 60000;
  // Oldest first. Each sample: [tempC, rh, heatC, coolC, flags]; null = unknown.
  JsonArray a = o["samples"].to<JsonArray>();
  const size_t start = (ringHead + SAMPLES - ringCount) % SAMPLES;
  for (size_t i = 0; i < ringCount; i++) {
    const Packed& p = ring[(start + i) % SAMPLES];
    JsonArray e = a.add<JsonArray>();
    auto put = [&](int16_t v) {
      if (v == INT16_MIN) e.add(nullptr);
      else e.add(v / 10.0f);
    };
    put(p.temp10);
    put(p.rh10);
    put(p.heat10);
    put(p.cool10);
    e.add(p.flags);
  }
  JsonArray dd = o["days"].to<JsonArray>();
  for (size_t i = 0; i < DAYS; i++) {
    if (!days[i].key) continue;
    JsonObject e = dd.add<JsonObject>();
    e["date"] = days[i].key;
    e["coolMin"] = days[i].coolMin;
    e["heatMin"] = days[i].heatMin;
    e["fanMin"] = days[i].fanMin;
  }
  o["filterHours"] = roundf(filterHoursUsed() * 10) / 10;
}

}  // namespace stats

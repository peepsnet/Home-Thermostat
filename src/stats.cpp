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
constexpr uint32_t RING_SAVE_MS = 30UL * 60UL * 1000UL;  // history blob: keep flash wear low
constexpr uint32_t RING_MAGIC = 0x48495331;                // "HIS1"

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
uint32_t lastSample = 0, lastSave = 0, lastTick = 0, lastRingSave = 0, bootMs = 0;
bool ringDirty = false;
// History restored from flash that still has to be aged by the time that
// passed while the thermostat was off (needs a valid clock).
bool ringRestorePending = false;
uint32_t ringSavedEpoch = 0;
struct RingBlob {
  uint32_t magic;
  uint32_t savedEpoch;  // 0 = clock was not set when saved
  uint16_t head, count;
  Packed ring[SAMPLES];
};
uint32_t filterSec = 0;
// Running total for the current calendar month (survives restarts, resets
// when the month changes).
struct Month {
  uint32_t key;  // YYYYMM, 0 = unset
  uint32_t coolMin, heatMin, fanMin;
};
Month month{};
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

void addMinutes(uint32_t& acc, uint16_t* dst, uint32_t* mdst) {
  while (acc >= 60000) {
    acc -= 60000;
    if (dst && *dst < 1440) (*dst)++;
    if (mdst) (*mdst)++;
  }
}

}  // namespace

void begin() {
  prefs.begin("stats", false);
  memset(days, 0, sizeof days);
  if (prefs.isKey("days") && prefs.getBytesLength("days") == sizeof days) prefs.getBytes("days", days, sizeof days);
  filterSec = prefs.getULong("filter", 0);
  if (prefs.getBytesLength("month") == sizeof month) prefs.getBytes("month", &month, sizeof month);
  if (prefs.getBytesLength("ring") == sizeof(RingBlob)) {
    RingBlob* b = new RingBlob;
    if (prefs.getBytes("ring", b, sizeof(RingBlob)) == sizeof(RingBlob) && b->magic == RING_MAGIC &&
        b->head < SAMPLES && b->count <= SAMPLES) {
      memcpy(ring, b->ring, sizeof ring);
      ringHead = b->head;
      ringCount = b->count;
      ringSavedEpoch = b->savedEpoch;
      ringRestorePending = ringCount > 0;
    }
    delete b;
  }
}

void saveRing() {
  if (!ringDirty) return;
  RingBlob* b = new RingBlob;
  memset(b, 0, sizeof *b);
  b->magic = RING_MAGIC;
  time_t t = time(nullptr);
  b->savedEpoch = t > 1700000000 ? (uint32_t)t : 0;  // 0 if the clock is not set
  b->head = ringHead;
  b->count = ringCount;
  memcpy(b->ring, ring, sizeof ring);
  prefs.putBytes("ring", b, sizeof(RingBlob));
  delete b;
  ringDirty = false;
}

void save() {
  prefs.putBytes("days", days, sizeof days);
  prefs.putBytes("month", &month, sizeof month);
  prefs.putULong("filter", filterSec);
  saveRing();
}

void loop(uint32_t now, bool y, bool g, bool w, const Sample& s, bool timeValid) {
  if (!started) {
    started = true;
    lastTick = now;
    bootMs = now;
    lastSample = now - SAMPLE_MS + 30000;  // first sample 30 s after boot
    lastSave = now;
    lastRingSave = now;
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
  Month* m = nullptr;
  if (d) {
    const uint32_t mk = days[0].key / 100;
    if (month.key != mk) month = {mk, 0, 0, 0};  // new month: start over
    m = &month;
  }
  addMinutes(accCool, d ? &d->coolMin : nullptr, m ? &m->coolMin : nullptr);
  addMinutes(accHeat, d ? &d->heatMin : nullptr, m ? &m->heatMin : nullptr);
  addMinutes(accFan, d ? &d->fanMin : nullptr, m ? &m->fanMin : nullptr);
  while (accFilter >= 1000) {
    accFilter -= 1000;
    filterSec++;
  }

  if (ringRestorePending && timeValid) {
    // Age the restored history by the time the thermostat was off: pad the gap
    // with "unknown" samples (no line, strips off), or drop it if over 24 h.
    ringRestorePending = false;
    time_t t = time(nullptr);
    if (ringSavedEpoch && t > (time_t)ringSavedEpoch) {
      const uint32_t gap = (uint32_t)t - ringSavedEpoch;
      const uint32_t missed = gap / (SAMPLE_MS / 1000);
      if (missed >= SAMPLES) {
        ringHead = ringCount = 0;
      } else {
        for (uint32_t i = 0; i < missed; i++) {
          ring[ringHead] = Packed{INT16_MIN, INT16_MIN, INT16_MIN, INT16_MIN, 0};
          ringHead = (ringHead + 1) % SAMPLES;
          if (ringCount < SAMPLES) ringCount++;
        }
      }
      ringDirty = true;
    }
  }
  // Hold new samples back (up to 10 min) until the clock is set, so the gap
  // padding above lands before them.
  if (ringRestorePending && now - bootMs >= 600000UL) ringRestorePending = false;
  if (now - lastSample >= SAMPLE_MS && !ringRestorePending) {
    lastSample = now;
    ringDirty = true;
    Packed p{pack(s.tempC), pack(s.humidity), pack(s.heatC), pack(s.coolC),
             (uint8_t)((s.y ? 1 : 0) | (s.g ? 2 : 0) | (s.w ? 4 : 0))};
    ring[ringHead] = p;
    ringHead = (ringHead + 1) % SAMPLES;
    if (ringCount < SAMPLES) ringCount++;
  }
  if (now - lastSave >= SAVE_MS) {
    lastSave = now;
    prefs.putBytes("days", days, sizeof days);
    prefs.putBytes("month", &month, sizeof month);
    prefs.putULong("filter", filterSec);
  }
  if (now - lastRingSave >= RING_SAVE_MS) {
    lastRingSave = now;
    saveRing();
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
  if (month.key) {
    JsonObject mo = o["month"].to<JsonObject>();
    mo["key"] = month.key;
    mo["coolMin"] = month.coolMin;
    mo["heatMin"] = month.heatMin;
    mo["fanMin"] = month.fanMin;
  }
  o["filterHours"] = roundf(filterHoursUsed() * 10) / 10;
}

}  // namespace stats

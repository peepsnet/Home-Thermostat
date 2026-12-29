#include "stats.h"

#include <LittleFS.h>
#include <Preferences.h>
#include <math.h>
#include <time.h>

namespace stats {
namespace {

constexpr size_t DAYS = 400;      // daily totals kept (just over a year)
constexpr size_t DAYS_OLD = 14;   // size of the table older versions saved (TAG_DAYS)
constexpr size_t DAYS_LIST = 14;  // days returned in the history strip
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


// ---- Persistence --------------------------------------------------------
// Everything lives in one file on the flash filesystem (/stats.bin), written
// to a temp file and renamed so a power cut keeps the old copy. It used to be
// NVS, but that 20 KB partition is shared with Matter and fills up: a save
// that no longer fits is refused and the history silently stops being kept.
//
// File: magic "STAT", then records of {tag u8, len u16, payload}. A record is
// only used when its length matches the struct it holds; unknown tags are
// skipped. RULE for future changes: never change what an existing tag means.
// Give a changed struct a NEW tag and keep reading the old tag (migrating it),
// so an update can never discard what the previous version saved.
constexpr uint32_t FILE_MAGIC = 0x54415453;  // "STAT"
constexpr uint8_t TAG_DAYS = 1, TAG_MONTH = 2, TAG_FILTER = 3, TAG_RING = 4,
                  TAG_DAYS2 = 5;  // 400-day table (TAG_DAYS held 14)
const char* FILE_PATH = "/stats.bin";
const char* FILE_TMP = "/stats.tmp";
bool fsOk = false;

bool putRec(File& f, uint8_t tag, const void* p, uint16_t len) {
  return f.write(&tag, 1) == 1 && f.write((const uint8_t*)&len, 2) == 2 &&
         f.write((const uint8_t*)p, len) == len;
}

bool writeFile() {
  if (!fsOk) return false;
  RingBlob* b = new RingBlob;
  memset(b, 0, sizeof *b);
  b->magic = RING_MAGIC;
  time_t t = time(nullptr);
  b->savedEpoch = t > 1700000000 ? (uint32_t)t : 0;  // 0 if the clock is not set
  b->head = ringHead;
  b->count = ringCount;
  memcpy(b->ring, ring, sizeof ring);
  bool ok = false;
  File f = LittleFS.open(FILE_TMP, "w");
  if (f) {
    const uint32_t magic = FILE_MAGIC;
    // Check what each write accepted instead of f.size(): the size of a file
    // still open for writing is not reliable, and it made every save look
    // failed, so nothing was ever kept across a restart.
    bool wrote = f.write((const uint8_t*)&magic, 4) == 4;
    wrote = putRec(f, TAG_DAYS2, days, sizeof days) && wrote;
    wrote = putRec(f, TAG_MONTH, &month, sizeof month) && wrote;
    wrote = putRec(f, TAG_FILTER, &filterSec, sizeof filterSec) && wrote;
    wrote = putRec(f, TAG_RING, b, sizeof(RingBlob)) && wrote;
    f.close();
    if (wrote) {
      LittleFS.remove(FILE_PATH);
      ok = LittleFS.rename(FILE_TMP, FILE_PATH);
    } else {
      LittleFS.remove(FILE_TMP);
    }
  }
  delete b;
  if (!ok) Serial.println("[stats] could not write the history file");
  else ringDirty = false;
  return ok;
}

void applyRing(const RingBlob* b) {
  if (b->magic != RING_MAGIC || b->head >= SAMPLES || b->count > SAMPLES) return;
  memcpy(ring, b->ring, sizeof ring);
  ringHead = b->head;
  ringCount = b->count;
  ringSavedEpoch = b->savedEpoch;
  ringRestorePending = ringCount > 0;
}

bool readFile() {
  File f = LittleFS.open(FILE_PATH, "r");
  if (!f) return false;
  uint32_t magic = 0;
  if (f.read((uint8_t*)&magic, 4) != 4 || magic != FILE_MAGIC) return false;
  uint8_t tag;
  uint16_t len;
  while (f.read(&tag, 1) == 1 && f.read((uint8_t*)&len, 2) == 2) {
    const size_t pos = f.position();
    if (tag == TAG_DAYS2 && len == sizeof days) f.read((uint8_t*)days, len);
    else if (tag == TAG_DAYS && len == sizeof(Day) * DAYS_OLD && days[0].key == 0)
      f.read((uint8_t*)days, len);  // saved by an older version: first 14 slots
    else if (tag == TAG_MONTH && len == sizeof month) f.read((uint8_t*)&month, len);
    else if (tag == TAG_FILTER && len == sizeof filterSec) f.read((uint8_t*)&filterSec, len);
    else if (tag == TAG_RING && len == sizeof(RingBlob)) {
      RingBlob* b = new RingBlob;
      if (f.read((uint8_t*)b, len) == len) applyRing(b);
      delete b;
    }
    if (!f.seek(pos + len)) break;
  }
  return true;
}

// One-time move of the old NVS copy into the file. The NVS keys are removed
// only after the file has been written, so a failure loses nothing.
void migrateFromNvs() {
  prefs.begin("stats", false);
  bool any = false;
  if (prefs.getBytesLength("days") == sizeof(Day) * DAYS_OLD) {
    prefs.getBytes("days", days, sizeof(Day) * DAYS_OLD);
    any = true;
  }
  if (prefs.getBytesLength("month") == sizeof month) prefs.getBytes("month", &month, sizeof month);
  filterSec = prefs.getULong("filter", 0);
  if (prefs.getBytesLength("ring") == sizeof(RingBlob)) {
    RingBlob* b = new RingBlob;
    if (prefs.getBytes("ring", b, sizeof(RingBlob)) == sizeof(RingBlob)) {
      applyRing(b);
      any = true;
    }
    delete b;
  }
  if (any || filterSec) {
    if (writeFile()) {
      prefs.remove("days");
      prefs.remove("month");
      prefs.remove("filter");
      prefs.remove("ring");
      Serial.println("[stats] moved the history out of NVS");
    }
  }
  prefs.end();
}

}  // namespace

void begin() {
  memset(days, 0, sizeof days);
  fsOk = LittleFS.begin(false);  // settings has mounted (and if needed formatted) it already
  if (!fsOk) {
    Serial.println("[stats] flash filesystem unavailable: history will not be kept");
    return;
  }
  if (!readFile()) migrateFromNvs();
}

void saveRing() { writeFile(); }

void save() { writeFile(); }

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
    writeFile();
  }
  if (now - lastRingSave >= RING_SAVE_MS) {
    lastRingSave = now;
    if (ringDirty) writeFile();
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
  for (size_t i = 0; i < DAYS_LIST; i++) {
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

// One calendar month of daily totals: {"ym":202612,"first":202601,
// "days":[[dayOfMonth,coolMin,heatMin,fanMin],...]}. `first` is the oldest
// month with data (0 = none yet).
void usageJson(uint32_t ym, JsonObject o) {
  o["ym"] = ym;
  uint32_t first = 0;
  for (size_t i = 0; i < DAYS; i++)
    if (days[i].key && (first == 0 || days[i].key / 100 < first)) first = days[i].key / 100;
  o["first"] = first;
  JsonArray a = o["days"].to<JsonArray>();
  for (size_t i = 0; i < DAYS; i++) {
    if (!days[i].key || days[i].key / 100 != ym) continue;
    JsonArray e = a.add<JsonArray>();
    e.add(days[i].key % 100);
    e.add(days[i].coolMin);
    e.add(days[i].heatMin);
    e.add(days[i].fanMin);
  }
}

}  // namespace stats

// Run-time statistics and history:
//  * minutes of cooling, heating and fan per day for the last 400 days (kept
//    in flash, saved every 15 minutes),
//  * fan hours since the last filter change (filter reminder),
//  * the last 24 hours of temperature, humidity, setpoints and equipment
//    state at 5-minute resolution (kept in RAM, saved to flash every 30 minutes
//    and before a restart/OTA, restored at boot; time off shows as a gap).
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

namespace stats {

struct Sample {
  float tempC;      // NAN when unknown
  float humidity;   // NAN when unknown
  float heatC;
  float coolC;
  bool y, g, w;
};

void begin();
// Call every loop with the relay state; `sample` is recorded every 5 min.
void loop(uint32_t nowMs, bool y, bool g, bool w, const Sample& sample, bool timeValid);

float filterHoursUsed();
bool filterDue(uint16_t limitHours);
void resetFilter();

void usageJson(uint32_t ym, JsonObject out);  // one month of daily totals (calendar)
void historyJson(JsonObject out);  // samples + daily totals + filter
void save();                       // flush counters to flash (before restart/OTA)

}  // namespace stats

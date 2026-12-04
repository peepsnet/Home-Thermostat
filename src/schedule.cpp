#include "schedule.h"

#include <Preferences.h>
#include <time.h>

#include "app.h"

namespace schedule {
namespace {

Preferences prefs;
Hold holdState = Hold::None;
bool awayOn = false;
int32_t appliedPeriod = -1;  // period instance last applied
uint32_t lastCheck = 0;
bool forceCheck = true;

const char* PERIOD_NAMES[SCHEDULE_PERIODS] = {"Wake", "Leave", "Return", "Sleep"};

struct Found {
  bool ok = false;
  int32_t instance = -1;  // yday * 10 + index of the day it started
  uint8_t index = 0;
  bool weekend = false;
  const SchedulePeriod* p = nullptr;
};

bool isWeekend(int wday) { return wday == 0 || wday == 6; }
const SchedulePeriod* table(bool weekend) { return weekend ? app::cfg().weekend : app::cfg().weekday; }

// The period in force at `minute` on a day with weekday `wday` / year-day `yday`.
Found current(int wday, int yday, int minute) {
  Found f;
  const SchedulePeriod* t = table(isWeekend(wday));
  int best = -1;
  for (int i = 0; i < (int)SCHEDULE_PERIODS; i++) {
    if (t[i].on && t[i].startMin <= minute && (best < 0 || t[i].startMin >= t[best].startMin)) best = i;
  }
  if (best >= 0) {
    f.ok = true;
    f.instance = yday * 10 + best;
    f.index = best;
    f.weekend = isWeekend(wday);
    f.p = &t[best];
    return f;
  }
  // Before today's first period: yesterday's last period still applies.
  const int pw = (wday + 6) % 7;
  const SchedulePeriod* y = table(isWeekend(pw));
  for (int i = 0; i < (int)SCHEDULE_PERIODS; i++) {
    if (y[i].on && (best < 0 || y[i].startMin >= y[best].startMin)) best = i;
  }
  if (best < 0) return f;  // no periods enabled at all
  f.ok = true;
  f.instance = ((yday + 365) % 366) * 10 + best;
  f.index = best;
  f.weekend = isWeekend(pw);
  f.p = &y[best];
  return f;
}

bool now(struct tm& tmv) { return getLocalTime(&tmv, 0); }

void save() {
  prefs.putUChar("hold", (uint8_t)holdState);
  prefs.putBool("away", awayOn);
}

void applyPeriod(const Found& f) {
  Serial.printf("[schedule] %s period: heat %.1f C, cool %.1f C\r\n", PERIOD_NAMES[f.index], f.p->heatC,
                f.p->coolC);
  app::setSetpointsFromSchedule(f.p->heatC, f.p->coolC);
}

}  // namespace

void begin() {
  prefs.begin("sched", false);
  holdState = (Hold)prefs.getUChar("hold", 0);
  if ((uint8_t)holdState > 2) holdState = Hold::None;
  awayOn = prefs.getBool("away", false);
  appliedPeriod = prefs.getInt("period", -1);
}

void refresh() { forceCheck = true; }

void loop(uint32_t nowMs, bool timeValid) {
  if (!forceCheck && nowMs - lastCheck < 5000) return;
  lastCheck = nowMs;
  const bool forced = forceCheck;
  forceCheck = false;
  if (awayOn || !timeValid || !app::cfg().scheduleEnabled) return;
  struct tm tmv;
  if (!now(tmv)) return;
  const Found f = current(tmv.tm_wday, tmv.tm_yday, tmv.tm_hour * 60 + tmv.tm_min);
  if (!f.ok) return;
  if (f.instance == appliedPeriod && !forced) return;
  const bool newPeriod = f.instance != appliedPeriod;
  appliedPeriod = f.instance;
  prefs.putInt("period", appliedPeriod);
  if (newPeriod && holdState == Hold::Temporary) {
    holdState = Hold::None;  // a temporary hold ends at the next period
    save();
  }
  if (holdState == Hold::None) applyPeriod(f);
}

void onManualSetpointChange() {
  if (awayOn) return;  // editing away setpoints by hand: leave hold alone
  if (app::cfg().scheduleEnabled && holdState == Hold::None) {
    holdState = Hold::Temporary;
    save();
  }
}

void setHold(Hold h) {
  holdState = h;
  save();
  if (h == Hold::None) refresh();  // resume: apply the current period now
}

Hold hold() { return holdState; }

void setAway(bool on) {
  if (on == awayOn) return;
  awayOn = on;
  if (on) {
    prefs.putFloat("prevH", app::ctl().heatSetpoint());
    prefs.putFloat("prevC", app::ctl().coolSetpoint());
    app::setSetpointsFromSchedule(app::cfg().awayHeatC, app::cfg().awayCoolC);
  } else if (app::cfg().scheduleEnabled && holdState != Hold::Permanent) {
    holdState = Hold::None;
    refresh();
  } else {
    app::setSetpointsFromSchedule(prefs.getFloat("prevH", app::ctl().heatSetpoint()),
                                  prefs.getFloat("prevC", app::ctl().coolSetpoint()));
  }
  save();
  Serial.printf("[schedule] Away %s\r\n", on ? "on" : "off");
}

bool away() { return awayOn; }

void stateJson(JsonObject o) {
  o["enabled"] = app::cfg().scheduleEnabled;
  o["hold"] = holdState == Hold::Permanent ? "permanent" : holdState == Hold::Temporary ? "temporary" : "none";
  o["away"] = awayOn;
  struct tm tmv;
  if (!app::cfg().scheduleEnabled || !now(tmv)) return;
  const int minute = tmv.tm_hour * 60 + tmv.tm_min;
  const Found f = current(tmv.tm_wday, tmv.tm_yday, minute);
  if (f.ok) o["period"] = PERIOD_NAMES[f.index];
  // Next enabled period start, today or tomorrow.
  for (int d = 0; d < 2; d++) {
    const int wday = (tmv.tm_wday + d) % 7;
    const SchedulePeriod* t = table(isWeekend(wday));
    int best = -1;
    for (int i = 0; i < (int)SCHEDULE_PERIODS; i++) {
      if (!t[i].on || (d == 0 && t[i].startMin <= minute)) continue;
      if (best < 0 || t[i].startMin < t[best].startMin) best = i;
    }
    if (best >= 0) {
      o["next"] = PERIOD_NAMES[best];
      o["nextStartMin"] = t[best].startMin;
      o["nextTomorrow"] = d == 1;
      o["nextHeatC"] = t[best].heatC;
      o["nextCoolC"] = t[best].coolC;
      break;
    }
  }
}

}  // namespace schedule

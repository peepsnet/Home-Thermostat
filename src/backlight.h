// Display backlight: day/night schedule, or an ambient light sensor that keeps
// the screen a set percentage brighter than the room. Drives a PWM pin when
// the board has one (PIN_BACKLIGHT >= 0); otherwise it only computes the
// level so the UI can show it.
#pragma once

#include <Arduino.h>

#include "settings.h"

namespace backlight {

void begin();
void loop(uint32_t nowMs, const AppConfig& cfg, bool timeValid);

// Briefly force full brightness (e.g. on touch); 0 cancels.
void wake(uint32_t forMs);

// Cap the output at this % (screensaver); 0 removes the cap. A touch wake still wins once the cap is removed.
void setCap(uint8_t pct);

uint8_t level();          // current output 0-100 %
int ambientPercent();     // last light sensor reading 0-100, or -1 if none
float ambientFilteredPercent();  // same, unrounded (-1 if none); debug display only
int ambientRaw();         // latest unfiltered 12-bit ADC count 0-4095 (-1 if none)
int ambientMilliVolts();  // latest unfiltered pin voltage in mV (-1 if none)

// Pure function, exposed for testing: target % for a given situation.
uint8_t target(const AppConfig& cfg, bool timeValid, int minuteOfDay, int ambientPct);

}  // namespace backlight

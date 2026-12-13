// Touchscreen GUI (LVGL 9 on a 240x320 portrait panel). Only built when
// USE_GUI=1. Everything it changes goes through the app:: API, so the screen,
// web UI, MQTT and Matter always agree.
#pragma once

#include <Arduino.h>

namespace gui {

#if USE_GUI
void splash();  // boot photo (no-op unless BOOT_SPLASH); call right after board detection
void begin();
void loop(uint32_t nowMs);
// Last touch: raw controller coordinates, the coordinates after rotation, and how long ago. False if none yet.
bool touchInfo(int& rawX, int& rawY, int& x, int& y, uint32_t& ageMs, uint8_t& rotation);
#else
inline void splash() {}
inline void begin() {}
inline void loop(uint32_t) {}
inline bool touchInfo(int&, int&, int&, int&, uint32_t&, uint8_t&) { return false; }
#endif

}  // namespace gui

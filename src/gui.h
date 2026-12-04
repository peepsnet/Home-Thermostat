// Touchscreen GUI (LVGL 9 on a 240x320 portrait panel). Only built when
// USE_GUI=1. Everything it changes goes through the app:: API, so the screen,
// web UI, MQTT and Matter always agree.
#pragma once

#include <Arduino.h>

namespace gui {

#if USE_GUI
void begin();
void loop(uint32_t nowMs);
#else
inline void begin() {}
inline void loop(uint32_t) {}
#endif

}  // namespace gui

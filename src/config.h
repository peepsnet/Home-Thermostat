// Hardware settings fixed at build time. Everything a user might want to
// change (heat on/off, lockouts, setpoints, Wi-Fi, brightness, MQTT...) lives
// in settings.h and is edited from the web UI or touchscreen.
//
// Pins can be overridden per board with -D flags in platformio.ini.
#pragma once

#include <stdint.h>

// ---------------------------------------------------------------------------
// Pins: the relay, sensor and backlight pins depend on the board and are
// picked at boot (board.cpp). Only the BOOT button is the same on both.
// ---------------------------------------------------------------------------
#ifndef PIN_BUTTON
#define PIN_BUTTON 0  // On-board BOOT button. Hold 5 s = Matter factory reset
#endif
#ifndef BACKLIGHT_ACTIVE_LOW
#define BACKLIGHT_ACTIVE_LOW 0
#endif

// Most cheap "5V relay module" boards switch ON when their IN pin is pulled
// LOW. Set to 0 for modules (or MOSFET/SSR drivers) that are active HIGH.
#ifndef RELAY_ACTIVE_LOW
#define RELAY_ACTIVE_LOW 1
#endif

// ---------------------------------------------------------------------------
// First-boot setpoints (Celsius). After that the last values are remembered.
// ---------------------------------------------------------------------------
constexpr float DEFAULT_COOL_SETPOINT_C = (76.0f - 32.0f) * 5.0f / 9.0f;  // 76 F
constexpr float DEFAULT_HEAT_SETPOINT_C = 20.0f;  // 68 F

// ---------------------------------------------------------------------------
// Sensor
// ---------------------------------------------------------------------------
constexpr uint32_t SENSOR_PERIOD_MS = 2000;          // read every 2 s
constexpr uint32_t SENSOR_MAX_AGE_MS = 30UL * 1000;  // no good reading for 30 s = fault
constexpr float SENSOR_MIN_VALID_C = -5.0f;
constexpr float SENSOR_MAX_VALID_C = 50.0f;

// How often to report temperature to Matter even if it has not changed.
constexpr uint32_t MATTER_REPORT_MS = 30UL * 1000UL;

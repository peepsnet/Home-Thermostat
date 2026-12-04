// Hardware and behaviour settings. Edit this file to match your wiring and
// HVAC equipment before flashing.
#pragma once

#include <stdint.h>

// ---------------------------------------------------------------------------
// Pin map (generic ESP32-S3-DevKitC-1)
//
// Chosen to avoid: strapping pins (0, 3, 45, 46), USB D-/D+ (19, 20),
// flash/PSRAM pins (26-37 on N8R8/N16R8 modules) and the RGB LED (48, or 38
// on some board revisions).
// ---------------------------------------------------------------------------
constexpr uint8_t PIN_RELAY_Y = 4;   // Cooling / compressor (R -> Y)
constexpr uint8_t PIN_RELAY_G = 5;   // Indoor fan          (R -> G)
constexpr uint8_t PIN_RELAY_W = 6;   // Electric heat       (R -> W)
constexpr uint8_t PIN_RELAY_OB = 7;  // Reserved: heat pump reversing valve (unused)

constexpr uint8_t PIN_ONEWIRE = 15;  // DS18B20 data, 4.7 kOhm pull-up to 3V3
constexpr uint8_t PIN_BUTTON = 0;    // On-board BOOT button. Hold 5 s = Matter factory reset

// Most cheap "5V relay module" boards switch ON when their IN pin is pulled
// LOW. Set false for modules (or MOSFET/SSR drivers) that are active HIGH.
constexpr bool RELAY_ACTIVE_LOW = true;

// ---------------------------------------------------------------------------
// Equipment
// ---------------------------------------------------------------------------
// Don's system: single-stage A/C (not a heat pump) + electric heat strips in
// the air handler, C wire present.
constexpr bool HEAT_ENABLED = true;

// Electric heat: the thermostat calls the blower (G) together with W so air
// always moves over the strips, then runs it FAN_OVERRUN_MS afterwards.
// Set false only for a gas furnace that controls its own blower.
constexpr bool FAN_WITH_HEAT = true;

// ---------------------------------------------------------------------------
// Control defaults (Celsius; F shown for reference)
// ---------------------------------------------------------------------------
constexpr float DEFAULT_COOL_SETPOINT_C = 24.5f;  // 76 F
constexpr float DEFAULT_HEAT_SETPOINT_C = 20.0f;  // 68 F
constexpr float HYSTERESIS_C = 0.5f;              // +/- 0.9 F around setpoint
// Matter enforces a 2.5 C gap between heat and cool setpoints in Auto.
constexpr float AUTO_DEADBAND_C = 2.5f;

constexpr uint32_t MIN_COMPRESSOR_OFF_MS = 5UL * 60UL * 1000UL;  // 5 min, also after boot
constexpr uint32_t MIN_COMPRESSOR_ON_MS = 3UL * 60UL * 1000UL;   // 3 min
constexpr uint32_t FAN_OVERRUN_MS = 60UL * 1000UL;               // 60 s after cooling or heat

// ---------------------------------------------------------------------------
// Sensor
// ---------------------------------------------------------------------------
constexpr uint32_t SENSOR_PERIOD_MS = 2000;          // read every 2 s
constexpr uint32_t SENSOR_MAX_AGE_MS = 30UL * 1000;  // no good reading for 30 s = fault
constexpr float SENSOR_MIN_VALID_C = -5.0f;
constexpr float SENSOR_MAX_VALID_C = 50.0f;
// Optional fixed calibration offset added to every reading.
constexpr float SENSOR_OFFSET_C = 0.0f;

// How often to report temperature to Matter even if it has not changed.
constexpr uint32_t MATTER_REPORT_MS = 30UL * 1000UL;

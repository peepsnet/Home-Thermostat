// Hardware settings fixed at build time. Everything a user might want to
// change (heat on/off, lockouts, setpoints, Wi-Fi, brightness, MQTT...) lives
// in settings.h and is edited from the web UI or touchscreen.
//
// Pins can be overridden per board with -D flags in platformio.ini.
#pragma once

#include <stdint.h>

// ---------------------------------------------------------------------------
// Pin map (default: generic ESP32-S3-DevKitC-1)
//
// Chosen to avoid: strapping pins (0, 3, 45, 46), USB D-/D+ (19, 20),
// flash/PSRAM pins (26-37 on N8R8/N16R8 modules) and the RGB LED (48, or 38
// on some board revisions).
// ---------------------------------------------------------------------------
#ifndef PIN_RELAY_Y
#define PIN_RELAY_Y 4  // Cooling / compressor (R -> Y)
#endif
#ifndef PIN_RELAY_G
#define PIN_RELAY_G 5  // Indoor fan          (R -> G)
#endif
#ifndef PIN_RELAY_W
#define PIN_RELAY_W 6  // Electric heat       (R -> W)
#endif
#ifndef PIN_RELAY_OB
#define PIN_RELAY_OB 7  // Reserved: heat pump reversing valve (driven off)
#endif
#ifndef PIN_ONEWIRE
#define PIN_ONEWIRE 15  // DS18B20 data, 4.7 kOhm pull-up to 3V3
#endif
#ifndef PIN_BUTTON
#define PIN_BUTTON 0  // On-board BOOT button. Hold 5 s = Matter factory reset
#endif
// Display backlight PWM pin, -1 if the board has no display.
#ifndef PIN_BACKLIGHT
#define PIN_BACKLIGHT -1
#endif
#ifndef BACKLIGHT_ACTIVE_LOW
#define BACKLIGHT_ACTIVE_LOW 0
#endif
// Ambient light sensor (photoresistor divider) on an ADC1 pin, -1 if none.
#ifndef PIN_LIGHT_SENSOR
#define PIN_LIGHT_SENSOR -1
#endif

// Optional SHT31 humidity sensor (I2C). -1 disables.
#ifndef PIN_I2C_SDA
#define PIN_I2C_SDA 8
#endif
#ifndef PIN_I2C_SCL
#define PIN_I2C_SCL 9
#endif

// Which I2C controller the SHT31 uses: 0 = Wire, 1 = Wire1. Boards whose
// touch panel owns Wire on other pins put the SHT31 on Wire1.
#ifndef SENSOR_I2C_BUS
#define SENSOR_I2C_BUS 0
#endif

// 1 on boards where the devkit RGB LED pin (GPIO48) is wired to something
// else (e.g. a touch interrupt).
#ifndef NO_RGB_LED
#define NO_RGB_LED 0
#endif

// Most cheap "5V relay module" boards switch ON when their IN pin is pulled
// LOW. Set to 0 for modules (or MOSFET/SSR drivers) that are active HIGH.
#ifndef RELAY_ACTIVE_LOW
#define RELAY_ACTIVE_LOW 1
#endif

// ---------------------------------------------------------------------------
// First-boot setpoints (Celsius). After that the last values are remembered.
// ---------------------------------------------------------------------------
constexpr float DEFAULT_COOL_SETPOINT_C = 24.5f;  // 76 F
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

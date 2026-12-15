// Which hardware the firmware is running on, decided at boot. One firmware
// serves both supported boards:
//
//   touch28  PanelLan ZX2D80CE02S 2.8" touchscreen (SC05_X / WT32S3-28S PRO).
//            Thermostat wiring on its EXT IOs header.
//   devkit   Plain ESP32-S3 DevKitC-1, no screen.
//
// "Auto" (the default) looks for the touchscreen's touch controller; the
// web page can force either board (Settings > Equipment > Board).
#pragma once

#include <Arduino.h>

namespace board {

struct Board {
  const char* id;
  const char* name;
  bool display;
  int relayY, relayG, relayW, relayOB;
  int onewire;
  int sda, scl;  // SHT31 humidity sensor bus
  uint8_t sensorBus;  // 0 = Wire, 1 = Wire1 (the touch panel owns Wire)
  int backlight;      // PWM pin, -1 = none
  int lightSensor;    // ADC pin, -1 = none
  bool rgbLed;        // devkit RGB LED on GPIO48 (the touch interrupt on touch28)
};

// choice: 0 = auto, 1 = touch28, 2 = devkit (AppConfig::board).
void detect(uint8_t choice);
const Board& get();
bool touchBusStarted();  // the touch probe already called Wire.begin(8, 9)
bool autoDetected();  // true if "auto" picked it

}  // namespace board

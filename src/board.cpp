#include "board.h"

#include <Wire.h>

namespace board {
namespace {

// Pins from PanelLan's BSP (smartpanle/PanelLan-ESP32-SDK, ZX2D80CE02S-2432).
// GPIO 4/5/6 are its on-board RS485 chip; display/touch pins are in
// board_display.h and platformio.ini.
const Board TOUCH28 = {"touch28", "PanelLan 2.8\" touchscreen", true,
                       11, 12, 13, -1,  // relays Y G W (no O/B)
                       -1,              // no DS18B20: IO10 is the light sensor, temperature from the SHT3x
                       14, 21, 1,       // SHT3x on Wire1
                       47, 10, false};  // backlight 47, TEMT6000 on IO10 (ADC1 CH9)

const Board DEVKIT = {"devkit", "ESP32-S3 DevKitC-1 (no screen)", false,
                      4, 5, 6, 7,  // relays Y G W O/B
                      15,          // DS18B20
                      8, 9, 0,     // SHT31 on Wire
                      -1, -1, true};

const Board* cur = &DEVKIT;
bool wasAuto = false;
bool touchBus = false;  // Wire already started on the touch pins by the probe

// The touch controller (FT5x06, I2C 0x38 on GPIO 8/9) answers only on the
// touchscreen board. Its reset is shared with the LCD on GPIO 3 (active
// low), so release that first. On a bare devkit GPIO 3 is unused.
bool touchPresent() {
  pinMode(3, OUTPUT);
  digitalWrite(3, LOW);
  delay(10);
  digitalWrite(3, HIGH);
  delay(200);
  Wire.begin(8, 9, 400000);
  Wire.setTimeOut(20);
  bool found = false;
  for (int i = 0; i < 3 && !found; i++) {
    Wire.beginTransmission(0x38);
    found = Wire.endTransmission() == 0;
    if (!found) delay(50);
  }
  if (!found) {
    Wire.end();       // leave the pins alone for the devkit's own use
    pinMode(3, INPUT);
  }
  touchBus = found;
  return found;
}

}  // namespace

void detect(uint8_t choice) {
  if (choice == 1) cur = &TOUCH28;
  else if (choice == 2) cur = &DEVKIT;
  else {
    wasAuto = true;
    cur = touchPresent() ? &TOUCH28 : &DEVKIT;
  }
  Serial.printf("[board] %s (%s)\r\n", cur->name, wasAuto ? "detected" : "set in settings");
}

const Board& get() { return *cur; }
bool autoDetected() { return wasAuto; }
bool touchBusStarted() { return touchBus; }

}  // namespace board

#include "humidity.h"

#include <Wire.h>
#include <math.h>

#include "board.h"
#include "config.h"

namespace humidity {
namespace {

TwoWire* busPtr = &Wire;
#define bus (*busPtr)
bool enabled = false;

uint8_t addr = 0;
bool pending = false;
uint8_t failures = 0;  // consecutive bad reads; the sensor is dropped after a few
uint32_t requestedAt = 0, lastStart = 0, lastGood = 0, lastProbe = 0;
float tC = NAN, rh = NAN;

uint8_t crc8(const uint8_t* d, int n) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < n; i++) {
    crc ^= d[i];
    for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : (crc << 1);
  }
  return crc;
}

bool command(uint16_t cmd) {
  bus.beginTransmission(addr);
  bus.write(cmd >> 8);
  bus.write(cmd & 0xFF);
  return bus.endTransmission() == 0;
}

void probe() {
  for (uint8_t a : {0x44, 0x45}) {
    bus.beginTransmission(a);
    if (bus.endTransmission() == 0) {
      addr = a;
      Serial.printf("[sht31] found at 0x%02X\r\n", a);
      return;
    }
  }
  addr = 0;
}

// One failed read (noise on the bus, a NACK) must not cost 30 s of readings:
// the controller treats that as a sensor fault and switches everything off.
// Keep the sensor and try again on the next cycle; only after several in a
// row give up on it, and then look for it again soon.
void readFailed(uint32_t now) {
  if (++failures < 3) return;
  Serial.println("[sht31] reads keep failing, looking for the sensor again");
  failures = 0;
  addr = 0;
  lastProbe = now - 25000;  // re-probe in 5 s
  bus.end();
  bus.begin(board::get().sda, board::get().scl, 100000);
  bus.setTimeOut(20);
}

}  // namespace

void begin() {
  const board::Board& b = board::get();
  if (b.sda < 0 || b.scl < 0) return;
  busPtr = b.sensorBus == 1 ? &Wire1 : &Wire;
  bus.begin(b.sda, b.scl, 100000);
  bus.setTimeOut(20);
  enabled = true;
  probe();
}

bool poll(uint32_t now) {
  if (enabled) {
  if (!addr) {
    if (now - lastProbe >= 30000) {  // hot-plugged or recovered sensor
      lastProbe = now;
      probe();
    }
    return false;
  }
  if (pending) {
    if (now - requestedAt < 20) return false;
    pending = false;
    uint8_t d[6];
    if (bus.requestFrom(addr, (uint8_t)6) != 6) {
      readFailed(now);
      return false;
    }
    for (uint8_t& b : d) b = bus.read();
    if (crc8(d, 2) != d[2] || crc8(d + 3, 2) != d[5]) {
      readFailed(now);
      return false;
    }
    failures = 0;
    const uint16_t rawT = (d[0] << 8) | d[1];
    const uint16_t rawH = (d[3] << 8) | d[4];
    tC = -45.0f + 175.0f * rawT / 65535.0f;
    rh = 100.0f * rawH / 65535.0f;
    lastGood = now;
    return true;
  }
  if (now - lastStart >= 5000) {
    lastStart = now;
    if (command(0x2400)) {  // single shot, high repeatability, no clock stretch
      pending = true;
      requestedAt = now;
    } else {
      readFailed(now);
    }
  }
  }
  return false;
}

bool present() { return addr != 0; }
bool hasReading() { return lastGood != 0 && millis() - lastGood < 30000; }
float temperatureC() { return tC; }
float relativeHumidity() { return rh; }

}  // namespace humidity

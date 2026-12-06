// Non-blocking DS18B20 reader. Never stalls loop(): it starts a conversion,
// returns, and collects the result on a later call.
#pragma once

#include <DallasTemperature.h>
#include <OneWire.h>

class TempSensor {
 public:
  TempSensor();
  void begin(int pin);  // -1: no sensor on this board

  // Returns true when a fresh, plausible reading was stored in outC.
  bool poll(uint32_t nowMs, float& outC);

  bool present() const { return present_; }
  uint8_t deviceCount() const { return count_; }

 private:
  bool discover();

  OneWire bus_;
  int pin_ = -1;
  DallasTemperature dt_;
  DeviceAddress addr_{};
  bool present_ = false;
  bool pending_ = false;
  uint8_t count_ = 0;
  uint32_t requestedAt_ = 0;
  uint32_t lastStart_ = 0;
  uint32_t lastDiscovery_ = 0;
};

#include "sensor.h"

#include "config.h"

static constexpr uint8_t RESOLUTION_BITS = 12;  // 0.0625 C steps, 750 ms conversion
static constexpr uint32_t REDISCOVER_MS = 5000;

TempSensor::TempSensor() : dt_(&bus_) {}

void TempSensor::begin(int pin) {
  pin_ = pin;
  if (pin < 0) return;
  bus_.begin(pin);
  dt_.setWaitForConversion(false);  // async: never block loop()
  discover();
}

bool TempSensor::discover() {
  dt_.begin();
  count_ = dt_.getDeviceCount();
  present_ = count_ > 0 && dt_.getAddress(addr_, 0);
  if (present_) {
    dt_.setResolution(addr_, RESOLUTION_BITS);
    log_i("DS18B20 found (%u on bus), using first", count_);
  } else {
    static bool warned = false;  // rediscovery runs every few seconds: say it once
    if (!warned) log_w("No DS18B20 found on GPIO %u (will keep looking)", pin_);
    warned = true;
  }
  pending_ = false;
  return present_;
}

bool TempSensor::poll(uint32_t nowMs, float& outC) {
  if (pin_ < 0) return false;
  if (!present_) {
    if (nowMs - lastDiscovery_ >= REDISCOVER_MS) {
      lastDiscovery_ = nowMs;
      discover();
    }
    return false;
  }

  if (pending_) {
    if (nowMs - requestedAt_ < DallasTemperature::millisToWaitForConversion(RESOLUTION_BITS)) {
      return false;
    }
    pending_ = false;
    const float c = dt_.getTempC(addr_);
    if (c == DEVICE_DISCONNECTED_C) {
      log_w("DS18B20 read failed (disconnected or CRC error)");
      present_ = false;  // try to rediscover; controller faults if this persists
      lastDiscovery_ = nowMs;
      return false;
    }
    if (c == 85.0f) {
      // Power-on reset value: the sensor browned out or the conversion never
      // ran. Not a real room temperature, so discard it.
      log_w("DS18B20 returned 85.0 C power-on value, ignoring");
      return false;
    }
    outC = c;  // calibration offset is applied by the caller
    return true;
  }

  if (nowMs - lastStart_ >= SENSOR_PERIOD_MS) {
    lastStart_ = nowMs;
    dt_.requestTemperaturesByAddress(addr_);
    requestedAt_ = nowMs;
    pending_ = true;
  }
  return false;
}

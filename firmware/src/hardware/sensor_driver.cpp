#include "hardware/sensor_driver.h"
#include "hardware/board_pins.h"
#include <Adafruit_AHTX0.h>
#include <Adafruit_BME280.h>
#include <Adafruit_BMP280.h>
#include <Wire.h>
#include <math.h>

namespace {
Adafruit_BME280 bmeDriver;
Adafruit_BMP280 bmpDriver(&Wire);
Adafruit_AHTX0 ahtDriver;
}  // namespace

void SensorDriver::scanBus() {
  scannedCount_ = 0;
  for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission(true) == 0 && scannedCount_ < kMaxScannedAddresses) {
      scannedAddresses_[scannedCount_++] = addr;
    }
  }
}

bool SensorDriver::begin() {
  model_ = SensorModel::None;
  address_ = 0;
  ahtAddress_ = 0;
  hasBmp_ = false;
  hasAht_ = false;
  reading_ = SensorReading{};
#if !CLOCK_HARDWARE_ENABLED
  return false;
#else
  Wire.begin(CLOCK_I2C_SDA, CLOCK_I2C_SCL);
  Wire.setClock(100000);
  // 限制单次 I2C 事务超时，避免空载总线或异常上拉拖死启动流程
  Wire.setTimeOut(50);
  scanBus();

  for (uint8_t addr : {uint8_t(0x76), uint8_t(0x77)}) {
    if (bmeDriver.begin(addr, &Wire)) {
      model_ = SensorModel::Bme280;
      address_ = addr;
      sample();
      return true;
    }
  }

  // BMP280 常与 AHT20 组成温湿压二合一模块，不能检测到 BMP280 后就跳过 AHT20
  for (uint8_t addr : {uint8_t(0x76), uint8_t(0x77)}) {
    if (bmpDriver.begin(addr)) {
      hasBmp_ = true;
      address_ = addr;
      break;
    }
  }

  if (ahtDriver.begin(&Wire)) {
    hasAht_ = true;
    ahtAddress_ = 0x38;
    if (!hasBmp_) {
      address_ = ahtAddress_;
    }
  }

  if (hasBmp_ && hasAht_) {
    model_ = SensorModel::Bmp280Aht20;
  } else if (hasBmp_) {
    model_ = SensorModel::Bmp280;
  } else if (hasAht_) {
    model_ = SensorModel::Aht20;
  }

  if (detected()) {
    sample();
  }
  return detected();
#endif
}

bool SensorDriver::sample() {
  SensorReading next;
  if (model_ == SensorModel::None) {
    reading_ = next;
    return false;
  }

  if (model_ == SensorModel::Bme280) {
    next.temperatureC = bmeDriver.readTemperature();
    next.humidityPct = bmeDriver.readHumidity();
    next.pressureKpa = bmeDriver.readPressure() / 1000.0f;
    next.hasTemperature = isfinite(next.temperatureC);
    next.hasHumidity = isfinite(next.humidityPct);
    next.hasPressure = isfinite(next.pressureKpa);
    next.valid = next.hasTemperature;
  } else {
    if (hasBmp_) {
      next.temperatureC = bmpDriver.readTemperature();
      next.pressureKpa = bmpDriver.readPressure() / 1000.0f;
      next.hasTemperature = isfinite(next.temperatureC);
      next.hasPressure = isfinite(next.pressureKpa);
    }
    if (hasAht_) {
      sensors_event_t humidityEvt;
      sensors_event_t tempEvt;
      if (ahtDriver.getEvent(&humidityEvt, &tempEvt)) {
        if (isfinite(humidityEvt.relative_humidity)) {
          next.humidityPct = humidityEvt.relative_humidity;
          next.hasHumidity = true;
        }
        if (!next.hasTemperature && isfinite(tempEvt.temperature)) {
          next.temperatureC = tempEvt.temperature;
          next.hasTemperature = true;
        }
      }
    }
    next.valid = next.hasTemperature || next.hasHumidity || next.hasPressure;
  }

  reading_ = next;
  return reading_.valid;
}

const char* SensorDriver::modelName() const {
  switch (model_) {
    case SensorModel::Bme280:
      return "BME280";
    case SensorModel::Bmp280:
      return "BMP280";
    case SensorModel::Aht20:
      return "AHT20";
    case SensorModel::Bmp280Aht20:
      return "BMP280+AHT20";
    case SensorModel::None:
    default:
      return "None";
  }
}

String SensorDriver::scannedListText() const {
  if (scannedCount_ == 0) {
    return "none";
  }
  String out;
  for (uint8_t i = 0; i < scannedCount_; ++i) {
    if (i > 0) {
      out += ", ";
    }
    char buf[8];
    snprintf(buf, sizeof(buf), "0x%02X", scannedAddresses_[i]);
    out += buf;
  }
  return out;
}

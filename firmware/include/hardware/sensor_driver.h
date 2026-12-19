#pragma once
#include <Arduino.h>
#include <stdint.h>

/**
 * 功能：标识 I2C 自动探测到的室内环境传感器组合。
 * 参数：无；部分 ESP32 时钟板会把 BMP280 与 AHT20 焊接在同一模块上，因此单独保留组合态。
 * 用法：switch (sensor.model()) { ... }
 */
enum class SensorModel : uint8_t {
  None = 0,
  Bme280,
  Bmp280,
  Aht20,
  Bmp280Aht20,
};

/**
 * 功能：保存一次传感器采样结果与有效标志，缺失物理项保持 NAN 不伪造数值。
 * 参数：temperatureC 温度(°C)、humidityPct 湿度(%)、pressureKpa 气压(kPa)。
 * 用法：const SensorReading& r = sensor.reading(); if (r.hasPressure) ...
 */
struct SensorReading {
  bool valid = false;
  bool hasTemperature = false;
  bool hasHumidity = false;
  bool hasPressure = false;
  float temperatureC = NAN;
  float humidityPct = NAN;
  float pressureKpa = NAN;
};

/**
 * 功能：在 GPIO21/22 上执行安全 I2C 地址扫描，支持识别 BME280、BMP280、AHT20 及 BMP280+AHT20 组合。
 * 参数：无传感器连接时跳过采样且不阻塞设备启动。
 * 用法：SensorDriver sensor; sensor.begin(); sensor.sample();
 */
class SensorDriver {
 public:
  static constexpr uint8_t kMaxScannedAddresses = 16;

  bool begin();
  bool sample();
  bool detected() const { return model_ != SensorModel::None; }
  SensorModel model() const { return model_; }
  const char* modelName() const;
  uint8_t address() const { return address_; }
  uint8_t scannedCount() const { return scannedCount_; }
  uint8_t scannedAddress(uint8_t index) const {
    return index < scannedCount_ ? scannedAddresses_[index] : 0;
  }
  String scannedListText() const;
  const SensorReading& reading() const { return reading_; }

 private:
  void scanBus();

  SensorModel model_ = SensorModel::None;
  uint8_t address_ = 0;
  uint8_t ahtAddress_ = 0;
  bool hasBmp_ = false;
  bool hasAht_ = false;
  uint8_t scannedAddresses_[kMaxScannedAddresses] = {};
  uint8_t scannedCount_ = 0;
  SensorReading reading_;
};

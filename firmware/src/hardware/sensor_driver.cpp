#include "hardware/sensor_driver.h"
#include "hardware/board_pins.h"
#include "hardware/dht_logic.h"
#include <soc/gpio_struct.h>
#include <Adafruit_AHTX0.h>
#include <Adafruit_BME280.h>
#include <Adafruit_BMP280.h>
#include <Wire.h>
#include <math.h>

namespace {
Adafruit_BME280 bmeDriver;
Adafruit_BMP280 bmpDriver(&Wire);
Adafruit_AHTX0 ahtDriver;
portMUX_TYPE dhtMux = portMUX_INITIALIZER_UNLOCKED;
static_assert(CLOCK_DHT_PIN == 32, "DHT capture uses GPIO32 in the high bank");

// level 为当前电平，返回持续微秒数，超时返回 -1。例如 pulseUs(true) 测量数据位高脉冲。
// GPIO32 位于高寄存器第 0 位，直接读避免数字引脚封装给短脉冲引入额外延迟。
int IRAM_ATTR pulseUs(bool level) {
  const uint32_t start = micros();
  while ((GPIO.in1.val & 1U) == level) {
    if (micros() - start >= 110) return -1;
  }
  return int(micros() - start);
}

// bytes 为已清零的 5 字节缓冲区。例如 capture(bytes) 只在完整收到 40 位后返回 true。
// 释放开漏后依次等待总线上升、传感器应答低/高电平，再以高脉冲宽度区分 0 和 1。
bool IRAM_ATTR capture(uint8_t* bytes) {
  GPIO.out1_w1ts.val = 1U;
  if (pulseUs(false) < 0 || pulseUs(true) < 0 || pulseUs(false) < 40 || pulseUs(true) < 40) return false;
  for (int bit = 0; bit < 40; ++bit) {
    if (pulseUs(false) < 20) return false;
    const int width = pulseUs(true);
    if (width < 10) return false;
    if (width > 48) bytes[bit / 8] |= 0x80U >> (bit % 8);
  }
  return true;
}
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
  pinMode(CLOCK_DHT_PIN, INPUT_PULLUP);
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

bool SensorDriver::startPulse() {
  if (!CLOCK_HARDWARE_ENABLED || model_ == SensorModel::Bme280) return false;
  pinMode(CLOCK_DHT_PIN, INPUT_PULLUP | OUTPUT_OPEN_DRAIN);
  digitalWrite(CLOCK_DHT_PIN, LOW);
  pulseStartUs_ = micros();
  pulseLengthUs_ = dht::startMs(dhtType_, retryLong_) * 1000U;
  return true;
}

bool SensorDriver::pulseReady() const {
  return pulseLengthUs_ && micros() - pulseStartUs_ >= pulseLengthUs_;
}

void SensorDriver::cancelPulse() {
  if (!pulseLengthUs_) return;
  digitalWrite(CLOCK_DHT_PIN, HIGH);
  pulseLengthUs_ = 0;
}

bool SensorDriver::sample() {
  SensorReading next;
  dht::Frame frame{};
  if (pulseReady()) {
    uint8_t bytes[5] = {};
    // 只在应答期间保护脉宽测量，校验、浮点换算与 I²C 访问均在临界区外。
    portENTER_CRITICAL(&dhtMux);
    const bool complete = capture(bytes);
    portEXIT_CRITICAL(&dhtMux);
    pulseLengthUs_ = 0;
    if (complete) frame = dht::decode(bytes);
    if (frame.type) {
      dhtType_ = frame.type;
      retryLong_ = false;
      dhtStatus_ = "ok";
    } else {
      dhtStatus_ = !complete ? "timeout" : !dht::checksum(bytes) ? "checksum" : "invalid";
      retryLong_ = !retryLong_;
    }
  }

  const auto selected = dht::source(model_ == SensorModel::Bme280, frame.type != 0, hasAht_);
  if (selected == dht::Source::Bme) {
    dhtStatus_ = "inactive";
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
    // 先保留本轮 BMP 的温度和气压。仅完整有效的温湿度对才能覆盖温度，失败不沿用旧湿度。
    if (selected == dht::Source::Dht) {
      next.temperatureC = frame.temp / 10.0f;
      next.humidityPct = frame.rh / 10.0f;
      next.hasTemperature = next.hasHumidity = true;
    } else if (selected == dht::Source::Aht) {
      sensors_event_t humidityEvt{}, tempEvt{};
      if (ahtDriver.getEvent(&humidityEvt, &tempEvt)) {
        const float rh = humidityEvt.relative_humidity;
        if (rh >= 0 && rh <= 100) {
          next.humidityPct = rh;
          next.hasHumidity = true;
        }
        if ((next.hasHumidity || !next.hasTemperature) && isfinite(tempEvt.temperature)) {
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
  // 返回静态名称，避免屏幕上一帧的型号指针被下一帧改写。
  if (dhtType_ && !strcmp(dhtStatus_, "ok")) {
    if (hasBmp_) return dhtType_ == 11 ? "BMP280+DHT11" : "BMP280+DHT22";
    return dhtType_ == 11 ? "DHT11" : "DHT22";
  }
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

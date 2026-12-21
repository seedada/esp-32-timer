#pragma once
#include <stdint.h>
#include "buzzer_driver.h"
#include "display_driver.h"
#include "sensor_driver.h"
#include "tf_card_driver.h"

/**
 * 功能：汇总内部 LittleFS 资源区挂载与容量信息，供状态接口输出。
 * 参数：ready 为 true 时 totalBytes / usedBytes 有效。
 * 用法：const LittleFsState& fs = hardware.littleFs();
 */
struct LittleFsState {
  bool ready = false;
  uint32_t totalBytes = 0;
  uint32_t usedBytes = 0;
};

/**
 * 功能：按硬件安全顺序统一编排背光、屏幕、LittleFS、TF 卡与 I2C 传感器初始化。
 * 参数：无；所有挂载均关闭自动格式化以保护已有数据。
 * 用法：HardwareManager hardware; hardware.begin(); hardware.tick();
 */
class HardwareManager {
 public:
  void begin();
  void tick(bool otaBusy = false);

  DisplayDriver& display() { return display_; }
  const DisplayDriver& display() const { return display_; }
  SensorDriver& sensor() { return sensor_; }
  const SensorDriver& sensor() const { return sensor_; }
  BuzzerDriver& buzzer() { return buzzer_; }
  const BuzzerDriver& buzzer() const { return buzzer_; }
  const LittleFsState& littleFs() const { return littleFs_; }

 private:
  DisplayDriver display_;
  SensorDriver sensor_;
  BuzzerDriver buzzer_;
  LittleFsState littleFs_;
  uint32_t lastSensorSampleMs_ = 0;
};

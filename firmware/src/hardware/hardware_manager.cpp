#include "hardware/hardware_manager.h"
#include "hardware/board_pins.h"
#include <Arduino.h>
#include <LittleFS.h>

void HardwareManager::begin() {
  // 1. 先点亮背光并初始化屏幕，确保后续启动阶段可展示状态
  display_.begin();

  // 2. 只读挂载内部 LittleFS 资源区，严禁因分区空/格式不符而自动格式化
  littleFs_ = LittleFsState{};
  if (LittleFS.begin(false)) {
    littleFs_.ready = true;
    littleFs_.totalBytes = uint32_t(LittleFS.totalBytes());
    littleFs_.usedBytes = uint32_t(LittleFS.usedBytes());
  }

  // 3. 挂载软件 SPI TF 卡（GPIO 14/15/16/13），失败不阻断系统启动
  tfCard.begin();

  // 4. 在 GPIO 21/22 上执行安全 I2C 扫描与环境传感器自动识别
  sensor_.begin();
  lastSensorSampleMs_ = millis();

  // 5. 初始化 GPIO 33 无源蜂鸣器（LEDC 通道 0），开机保持静音高阻态
  buzzer_.begin();

  Serial.printf("[HW] display=%d (%dx%d) littlefs=%d tf=%s sensor=%s(0x%02X) buzzer=GPIO%d\n",
                display_.ready() ? 1 : 0,
                display_.width(),
                display_.height(),
                littleFs_.ready ? 1 : 0,
                tfCard.errorSummary().c_str(),
                sensor_.modelName(),
                sensor_.address(),
                CLOCK_BUZZER_PIN);
}

// otaBusy 只暂停采样，蜂鸣器仍需按时停止。例如 hardware.tick(otaService.isBusy())。
void HardwareManager::tick(bool otaBusy) {
  uint32_t now = millis();
  buzzer_.tick(now);
  if (otaBusy) {
    sensor_.cancelPulse();
  } else if (sensor_.pulseReady()) {
    sensor_.sample();
    lastSensorSampleMs_ = millis();
  } else if (now - lastSensorSampleMs_ >= 3000) {
    // 即使 I²C 没有设备也要探测 GPIO32。起始低电平跨循环保持，不在这里等待 18 ms。
    lastSensorSampleMs_ = now;
    if (!sensor_.startPulse()) sensor_.sample();
  }
}

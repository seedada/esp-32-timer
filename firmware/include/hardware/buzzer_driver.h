#pragma once
#include <stdint.h>
#include "hardware/buzzer_logic.h"

/**
 * 功能：蜂鸣器运行态快照，供诊断与 /api/buzzer/status 输出。
 */
struct BuzzerStatus {
  bool enabled = false;
  bool active = false;
  int pin = -1;
  uint8_t channel = 0;
  uint16_t freqHz = buzzer::kDefaultFreqHz;
  buzzer::Pattern pattern = buzzer::Pattern::BootShort;
  uint32_t elapsedMs = 0;
  uint32_t totalMs = 0;
};

/**
 * 功能：非阻塞驱动 GPIO33 无源蜂鸣器（LEDC 通道 0），对齐原厂停音解绑与高阻输入防漏电策略。
 * 参数：引脚、通道、默认频率均取自 board_pins.h；仅在相位跳变时操作 LEDC，避免高频重载引起杂音。
 * 用法：buzzer.begin(); buzzer.playPattern(buzzer::Pattern::BootShort); // 主循环周期调用 tick(millis())
 */
class BuzzerDriver {
 public:
  void begin();
  bool playPattern(buzzer::Pattern pattern);
  bool playCustom(buzzer::StepConfig cfg);
  void stop();
  void tick(uint32_t nowMs);
  BuzzerStatus status() const;

 private:
  void applyToneOn(uint16_t freqHz);
  void applyToneOff();
  void applyIdleHighZ();

  bool initialized_ = false;
  bool active_ = false;
  bool toneAttached_ = false;
  buzzer::Pattern pattern_ = buzzer::Pattern::BootShort;
  buzzer::StepConfig current_{};
  uint32_t startedMs_ = 0;
  uint32_t lastElapsedMs_ = 0;
};

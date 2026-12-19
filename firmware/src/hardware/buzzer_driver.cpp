#include "hardware/buzzer_driver.h"
#include "hardware/board_pins.h"
#include <Arduino.h>

void BuzzerDriver::begin() {
#if CLOCK_BUZZER_PIN >= 0
  // LEDC 通道 0 属于高速组，与背光通道 8（低速组）独立定时器互不干扰
  ledcSetup(CLOCK_BUZZER_CHANNEL, CLOCK_BUZZER_FREQ_HZ, CLOCK_BUZZER_BITS);
  initialized_ = true;
  // 开机保持静音高阻态，未收到明确触发指令前不主动发声
  stop();
#else
  initialized_ = false;
  active_ = false;
  toneAttached_ = false;
#endif
}

bool BuzzerDriver::playPattern(buzzer::Pattern pattern) {
  if (pattern == buzzer::Pattern::Custom) return false;
#if CLOCK_BUZZER_PIN >= 0
  if (!initialized_) return false;
  current_ = buzzer::patternConfig(pattern);
  pattern_ = pattern;
  startedMs_ = millis();
  lastElapsedMs_ = 0;
  active_ = true;
  applyToneOn(current_.freqHz);
  return true;
#else
  (void)pattern;
  return false;
#endif
}

bool BuzzerDriver::playCustom(buzzer::StepConfig cfg) {
#if CLOCK_BUZZER_PIN >= 0
  if (!initialized_ || !buzzer::sanitizeCustomConfig(cfg)) return false;
  current_ = cfg;
  pattern_ = buzzer::Pattern::Custom;
  startedMs_ = millis();
  lastElapsedMs_ = 0;
  active_ = true;
  applyToneOn(current_.freqHz);
  return true;
#else
  (void)cfg;
  return false;
#endif
}

void BuzzerDriver::stop() {
  active_ = false;
  lastElapsedMs_ = 0;
#if CLOCK_BUZZER_PIN >= 0
  applyIdleHighZ();
#else
  toneAttached_ = false;
#endif
}

void BuzzerDriver::tick(uint32_t nowMs) {
  if (!active_) return;
#if CLOCK_BUZZER_PIN >= 0
  uint32_t elapsed = nowMs - startedMs_;
  lastElapsedMs_ = elapsed;
  buzzer::Phase phase = buzzer::evaluatePhase(current_, elapsed);
  if (phase == buzzer::Phase::Finished) {
    stop();
    return;
  }
  // 仅在相位切换边沿操作 LEDC，防止每次 loop 重复 attach/writeTone 打断方波产生咔嗒声
  if (phase == buzzer::Phase::On && !toneAttached_) {
    applyToneOn(current_.freqHz);
  } else if (phase == buzzer::Phase::Off && toneAttached_) {
    applyToneOff();
  }
#else
  (void)nowMs;
  stop();
#endif
}

BuzzerStatus BuzzerDriver::status() const {
  BuzzerStatus st;
#if CLOCK_BUZZER_PIN >= 0
  st.enabled = initialized_;
  st.active = active_;
  st.pin = CLOCK_BUZZER_PIN;
  st.channel = CLOCK_BUZZER_CHANNEL;
  st.freqHz = active_ ? current_.freqHz : CLOCK_BUZZER_FREQ_HZ;
  st.pattern = pattern_;
  st.elapsedMs = active_ ? lastElapsedMs_ : 0;
  st.totalMs = active_ ? buzzer::totalDurationMs(current_) : 0;
#endif
  return st;
}

void BuzzerDriver::applyToneOn(uint16_t freqHz) {
#if CLOCK_BUZZER_PIN >= 0
  ledcAttachPin(CLOCK_BUZZER_PIN, CLOCK_BUZZER_CHANNEL);
  ledcWriteTone(CLOCK_BUZZER_CHANNEL, static_cast<double>(freqHz));
  toneAttached_ = true;
#else
  (void)freqHz;
#endif
}

void BuzzerDriver::applyToneOff() {
#if CLOCK_BUZZER_PIN >= 0
  // 对齐原厂 app0 0x400fb884 停顿分支：解绑 LEDC 输出
  ledcDetachPin(CLOCK_BUZZER_PIN);
  toneAttached_ = false;
#endif
}

void BuzzerDriver::applyIdleHighZ() {
#if CLOCK_BUZZER_PIN >= 0
  // 对齐原厂 app0 0x400fb7f0 停音回调：解绑后切高阻输入防止待机底噪或驱动管漏电
  ledcDetachPin(CLOCK_BUZZER_PIN);
  pinMode(CLOCK_BUZZER_PIN, INPUT);
  toneAttached_ = false;
#endif
}

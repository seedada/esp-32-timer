#pragma once
#include <stdint.h>
#include <string.h>

/**
 * 功能：定义原厂参考蜂鸣节拍与纯时间状态机计算，供驱动与主机端离线断言复用。
 * 参数：节奏公式对齐原厂 EasyBuzzer 状态机（app0 0x400fb808），零 Arduino 依赖。
 * 用法：const auto cfg = buzzer::patternConfig(buzzer::Pattern::AlarmDouble);
 */
namespace buzzer {

constexpr uint16_t kDefaultFreqHz = 2700U;
constexpr uint16_t kMinFreqHz = 200U;
constexpr uint16_t kMaxFreqHz = 8000U;
constexpr uint16_t kMinOnMs = 20U;
constexpr uint16_t kMaxOnMs = 2000U;
constexpr uint16_t kMaxOffMs = 2000U;
constexpr uint8_t kMaxBeepsPerCycle = 5U;
constexpr uint16_t kMaxPauseMs = 3000U;
constexpr uint8_t kMaxCycles = 8U;

enum class Pattern : uint8_t {
  BootShort = 0,
  HourlyChime = 1,
  AlarmDouble = 2,
  LongSingle = 3,
  Custom = 4,
};

enum class Phase : uint8_t {
  Finished = 0,
  Off = 1,
  On = 2,
};

struct StepConfig {
  uint16_t freqHz;
  uint16_t onMs;
  uint16_t offMs;
  uint8_t beeps;
  uint16_t pauseMs;
  uint8_t cycles;
};

/**
 * 功能：返回与原厂 app0 全部 5 处调用完全对应的 4 组参考节拍。
 */
constexpr StepConfig patternConfig(Pattern pattern) {
  return pattern == Pattern::BootShort
             ? StepConfig{kDefaultFreqHz, 100U, 100U, 1U, 1000U, 1U}
             : (pattern == Pattern::HourlyChime
                    ? StepConfig{kDefaultFreqHz, 200U, 500U, 1U, 1000U, 1U}
                    : (pattern == Pattern::AlarmDouble
                           ? StepConfig{kDefaultFreqHz, 200U, 100U, 2U, 1000U, 8U}
                           : (pattern == Pattern::LongSingle
                                  ? StepConfig{kDefaultFreqHz, 600U, 200U, 1U, 1000U, 1U}
                                  : StepConfig{kDefaultFreqHz, 100U, 100U, 1U, 1000U, 1U})));
}

inline const char* patternName(Pattern pattern) {
  switch (pattern) {
    case Pattern::BootShort:
      return "boot_short";
    case Pattern::HourlyChime:
      return "hourly_chime";
    case Pattern::AlarmDouble:
      return "alarm_double";
    case Pattern::LongSingle:
      return "long_single";
    case Pattern::Custom:
      return "custom";
    default:
      return "unknown";
  }
}

inline bool parsePattern(const char* text, Pattern& out) {
  if (!text || text[0] == '\0') return false;
  if (strcmp(text, "boot_short") == 0) {
    out = Pattern::BootShort;
    return true;
  }
  if (strcmp(text, "hourly_chime") == 0) {
    out = Pattern::HourlyChime;
    return true;
  }
  if (strcmp(text, "alarm_double") == 0) {
    out = Pattern::AlarmDouble;
    return true;
  }
  if (strcmp(text, "long_single") == 0) {
    out = Pattern::LongSingle;
    return true;
  }
  return false;
}

/**
 * 功能：计算单轮周期毫秒数，对齐原厂 offMs 从末尾扣除的公式（beeps * (on + off) + pause - off）。
 *       当 beeps=1、on=100、off=100、pause=1000 时，单轮为 1100 ms。
 */
constexpr uint32_t cyclePeriodMs(const StepConfig& cfg) {
  return (cfg.beeps == 0U || cfg.cycles == 0U || cfg.onMs == 0U)
             ? 0UL
             : ((static_cast<uint32_t>(cfg.beeps) *
                 (static_cast<uint32_t>(cfg.onMs) + static_cast<uint32_t>(cfg.offMs))) +
                static_cast<uint32_t>(cfg.pauseMs) >
                        static_cast<uint32_t>(cfg.offMs)
                    ? (static_cast<uint32_t>(cfg.beeps) *
                       (static_cast<uint32_t>(cfg.onMs) + static_cast<uint32_t>(cfg.offMs))) +
                          static_cast<uint32_t>(cfg.pauseMs) - static_cast<uint32_t>(cfg.offMs)
                    : 0UL);
}

constexpr uint32_t totalDurationMs(const StepConfig& cfg) {
  return cyclePeriodMs(cfg) * static_cast<uint32_t>(cfg.cycles);
}

/**
 * 功能：根据已播放毫秒数判定当前应发声、停顿还是结束。
 *       保护除零边界：周期为 0 或超出总时长时直接返回 Finished。
 */
constexpr Phase evaluatePhase(const StepConfig& cfg, uint32_t elapsedMs) {
  return (cyclePeriodMs(cfg) == 0UL || elapsedMs >= totalDurationMs(cfg))
             ? Phase::Finished
             : (((elapsedMs % cyclePeriodMs(cfg)) <
                 (static_cast<uint32_t>(cfg.beeps) *
                  (static_cast<uint32_t>(cfg.onMs) + static_cast<uint32_t>(cfg.offMs)))) &&
                        (((elapsedMs % cyclePeriodMs(cfg)) %
                          (static_cast<uint32_t>(cfg.onMs) + static_cast<uint32_t>(cfg.offMs))) <
                         static_cast<uint32_t>(cfg.onMs))
                    ? Phase::On
                    : Phase::Off);
}

inline bool sanitizeCustomConfig(StepConfig& cfg) {
  if (cfg.freqHz < kMinFreqHz || cfg.freqHz > kMaxFreqHz) return false;
  if (cfg.onMs < kMinOnMs || cfg.onMs > kMaxOnMs) return false;
  if (cfg.offMs > kMaxOffMs) return false;
  if (cfg.beeps == 0U || cfg.beeps > kMaxBeepsPerCycle) return false;
  if (cfg.pauseMs > kMaxPauseMs) return false;
  if (cfg.cycles == 0U || cfg.cycles > kMaxCycles) return false;
  if (cyclePeriodMs(cfg) == 0UL) return false;
  return true;
}

}  // namespace buzzer

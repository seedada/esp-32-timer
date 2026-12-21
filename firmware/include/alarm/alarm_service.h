#pragma once
#include <Arduino.h>
#include <stdint.h>
#include "alarm/alarm_logic.h"
#include "hardware/hardware_manager.h"

/**
 * 功能：汇总整点报时与闹钟运行态，供 /api/alarm/config 输出。
 */
struct AlarmRuntimeStatus {
  bool timeSynced = false;
  bool ringing = false;
  const char* reason = "none";
  const char* pattern = "boot_short";
  char localTime[24]{};
};

namespace clock_alarm {

/**
 * 功能：管理整点报时与最多 5 组闹钟的 NVS 持久化及定时触发，联动 BuzzerDriver 播音。
 * 原因：独立命名空间 clock_v2_alm 避免覆盖已有外观/历史配置；单次闹钟触发即落盘防止重启复响。
 */
class AlarmService {
 public:
  void begin(HardwareManager& hardware);
  void tick();

  const AlarmConfig& config() const { return config_; }
  bool updateConfig(const AlarmConfig& next, String& errOut);
  AlarmRuntimeStatus runtime() const;

  void notifyManualTrigger(const char* reason = "manual");
  void notifyStopped();

 private:
  void loadConfig();
  bool saveConfig(const AlarmConfig& cfg) const;
  LocalClockTime readLocalClock() const;

  HardwareManager* hardware_ = nullptr;
  AlarmConfig config_{};
  EvalTracker tracker_{};
  uint32_t lastCheckMs_ = 0;
  const char* activeReason_ = "none";
};

}  // namespace clock_alarm

#include "alarm/alarm_service.h"
#include <Preferences.h>
#include <time.h>

namespace clock_alarm {
namespace {

constexpr const char* kPrefsNs = "clock_v2_alm";
constexpr time_t kMinValidEpoch = 1704067200L;  // 2024-01-01 00:00:00 UTC

}  // namespace

void AlarmService::begin(HardwareManager& hardware) {
  hardware_ = &hardware;
  tracker_ = EvalTracker{};
  activeReason_ = "none";
  lastCheckMs_ = millis();
  loadConfig();
  Serial.printf("[ALARM] chime=%d (%02u-%02u) ns=%s\n",
                config_.chimeEnabled ? 1 : 0,
                static_cast<unsigned>(config_.chimeStartHour),
                static_cast<unsigned>(config_.chimeEndHour),
                kPrefsNs);
}

void AlarmService::loadConfig() {
  config_ = AlarmConfig{};
  Preferences prefs;
  if (!prefs.begin(kPrefsNs, true)) {
    return;
  }
  config_.chimeEnabled = prefs.getBool("ch_en", config_.chimeEnabled);
  config_.chimeStartHour = prefs.getUChar("ch_s", config_.chimeStartHour);
  config_.chimeEndHour = prefs.getUChar("ch_e", config_.chimeEndHour);
  for (size_t i = 0; i < kMaxAlarms; ++i) {
    char key[8];
    snprintf(key, sizeof(key), "a%u", static_cast<unsigned>(i));
    uint32_t packed = prefs.getUInt(key, 0xFFFFFFFFUL);
    if (packed != 0xFFFFFFFFUL) {
      config_.alarms[i].enabled = (packed & 0x01UL) != 0UL;
      config_.alarms[i].hour = static_cast<uint8_t>((packed >> 8) & 0xFFUL);
      config_.alarms[i].minute = static_cast<uint8_t>((packed >> 16) & 0xFFUL);
      config_.alarms[i].daysMask = static_cast<uint8_t>((packed >> 24) & 0xFFUL);
    }
  }
  prefs.end();
  sanitizeConfig(config_);
}

bool AlarmService::saveConfig() const {
  Preferences prefs;
  if (!prefs.begin(kPrefsNs, false)) {
    return false;
  }
  prefs.putBool("ch_en", config_.chimeEnabled);
  prefs.putUChar("ch_s", config_.chimeStartHour);
  prefs.putUChar("ch_e", config_.chimeEndHour);
  for (size_t i = 0; i < kMaxAlarms; ++i) {
    char key[8];
    snprintf(key, sizeof(key), "a%u", static_cast<unsigned>(i));
    uint32_t packed = (config_.alarms[i].enabled ? 1UL : 0UL) |
                      (static_cast<uint32_t>(config_.alarms[i].hour) << 8) |
                      (static_cast<uint32_t>(config_.alarms[i].minute) << 16) |
                      (static_cast<uint32_t>(config_.alarms[i].daysMask) << 24);
    prefs.putUInt(key, packed);
  }
  prefs.end();
  return true;
}

bool AlarmService::updateConfig(const AlarmConfig& next, String& errOut) {
  if (!isValidConfig(next)) {
    errOut = "时间或星期参数超出合法范围";
    return false;
  }
  config_ = next;
  if (!saveConfig()) {
    errOut = "写入 NVS 失败";
    return false;
  }
  return true;
}

LocalClockTime AlarmService::readLocalClock() const {
  LocalClockTime out{};
  time_t now = time(nullptr);
  if (now < kMinValidEpoch) {
    return out;
  }
  struct tm info;
  localtime_r(&now, &info);
  out.synced = true;
  out.year = static_cast<uint16_t>(info.tm_year + 1900);
  out.yday = static_cast<uint16_t>(info.tm_yday);
  out.hour = static_cast<uint8_t>(info.tm_hour);
  out.minute = static_cast<uint8_t>(info.tm_min);
  out.second = static_cast<uint8_t>(info.tm_sec);
  out.tmWday = static_cast<uint8_t>(info.tm_wday);
  return out;
}

void AlarmService::tick() {
  if (!hardware_) return;
  if (!hardware_->buzzer().status().active && activeReason_[0] != 'n') {
    activeReason_ = "none";
  }

  uint32_t nowMs = millis();
  if (nowMs - lastCheckMs_ < 250UL) return;
  lastCheckMs_ = nowMs;

  LocalClockTime local = readLocalClock();
  EvalResult res = evaluateTick(config_, local, tracker_);
  tracker_.lastAlarmMinuteKey = res.nextAlarmMinuteKey;
  tracker_.lastChimeHourKey = res.nextChimeHourKey;

  if (res.triggerAlarm) {
    bool clearedAny = false;
    for (size_t i = 0; i < kMaxAlarms; ++i) {
      if (res.clearOnceMask[i] && config_.alarms[i].enabled) {
        config_.alarms[i].enabled = false;
        clearedAny = true;
      }
    }
    // 单次闹钟响起即落盘关闭状态，防止响铃途中重启后再次触发
    if (clearedAny) {
      saveConfig();
    }
    if (hardware_->buzzer().playPattern(buzzer::Pattern::AlarmDouble)) {
      activeReason_ = "alarm";
    }
    Serial.printf("[ALARM] trigger alarm at %02u:%02u\n",
                  static_cast<unsigned>(local.hour),
                  static_cast<unsigned>(local.minute));
  } else if (res.triggerChime) {
    if (hardware_->buzzer().playPattern(buzzer::Pattern::HourlyChime)) {
      activeReason_ = "chime";
    }
    Serial.printf("[ALARM] trigger hourly chime at %02u:00\n",
                  static_cast<unsigned>(local.hour));
  }
}

void AlarmService::notifyManualTrigger(const char* reason) {
  activeReason_ = (reason && reason[0] != '\0') ? reason : "manual";
}

void AlarmService::notifyStopped() {
  activeReason_ = "none";
}

AlarmRuntimeStatus AlarmService::runtime() const {
  AlarmRuntimeStatus st;
  time_t now = time(nullptr);
  if (now >= kMinValidEpoch) {
    struct tm info;
    localtime_r(&now, &info);
    st.timeSynced = true;
    snprintf(st.localTime,
             sizeof(st.localTime),
             "%04d-%02d-%02d %02d:%02d:%02d",
             info.tm_year + 1900,
             info.tm_mon + 1,
             info.tm_mday,
             info.tm_hour,
             info.tm_min,
             info.tm_sec);
  }
  if (hardware_) {
    BuzzerStatus bs = hardware_->buzzer().status();
    st.ringing = bs.active;
    st.pattern = buzzer::patternName(bs.pattern);
    st.reason = bs.active ? activeReason_ : "none";
  }
  return st;
}

}  // namespace clock_alarm

#pragma once
#include <stddef.h>
#include <stdint.h>

/**
 * 功能：定义整点报时与多组闹钟的数据结构及纯时间判定逻辑，零 Arduino 依赖。
 * 原因：拆出纯函数后可在编译期用 static_assert 穷举跨午夜、防重入与单次自动关闭边界。
 */
// 避开 POSIX unistd.h 中的全局函数 alarm(unsigned)
namespace clock_alarm {

constexpr size_t kMaxAlarms = 5U;
constexpr uint8_t kAllDaysMask = 0x7FU;
constexpr uint8_t kWorkdaysMask = 0x1FU;
constexpr uint8_t kDefaultChimeStartHour = 8U;
constexpr uint8_t kDefaultChimeEndHour = 22U;
constexpr uint8_t kTriggerSecondWindow = 15U;

struct AlarmItem {
  bool enabled;
  uint8_t hour;
  uint8_t minute;
  // bit0=周一 .. bit6=周日；0 表示仅响一次，触发后自动关闭
  uint8_t daysMask;
};

struct AlarmConfig {
  bool chimeEnabled = false;
  uint8_t chimeStartHour = kDefaultChimeStartHour;
  uint8_t chimeEndHour = kDefaultChimeEndHour;
  // 禁用和删除含义不同，只有前 alarmCount 项属于用户列表。
  uint8_t alarmCount = 0;
  AlarmItem alarms[kMaxAlarms]{};
};

struct LocalClockTime {
  bool synced;
  uint16_t year;
  uint16_t yday;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
  // POSIX tm_wday：0=周日 .. 6=周六
  uint8_t tmWday;
};

struct EvalTracker {
  uint32_t lastAlarmMinuteKey;
  uint32_t lastChimeHourKey;
};

struct EvalResult {
  bool triggerAlarm = false;
  bool triggerChime = false;
  bool clearOnceMask[kMaxAlarms]{false, false, false, false, false};
  uint32_t nextAlarmMinuteKey = 0U;
  uint32_t nextChimeHourKey = 0U;
};

constexpr uint8_t tmWdayToMondayBit(uint8_t tmWday) {
  return tmWday == 0U ? 6U : static_cast<uint8_t>(tmWday - 1U);
}

/**
 * 功能：判断当前整点是否落在报时区间（含首尾）；start > end 时按跨午夜区间处理。
 */
constexpr bool isHourInChimeWindow(uint8_t hour, uint8_t startHour, uint8_t endHour) {
  return hour <= 23U && startHour <= 23U && endHour <= 23U &&
         (startHour <= endHour ? (hour >= startHour && hour <= endHour)
                               : (hour >= startHour || hour <= endHour));
}

constexpr uint32_t makeMinuteKey(const LocalClockTime& now) {
  return ((static_cast<uint32_t>(now.year) * 400UL + static_cast<uint32_t>(now.yday)) * 1440UL +
          static_cast<uint32_t>(now.hour) * 60UL + static_cast<uint32_t>(now.minute)) +
         1UL;
}

constexpr uint32_t makeHourKey(const LocalClockTime& now) {
  return ((static_cast<uint32_t>(now.year) * 400UL + static_cast<uint32_t>(now.yday)) * 24UL +
          static_cast<uint32_t>(now.hour)) +
         1UL;
}

constexpr bool isValidItem(const AlarmItem& item) {
  return item.hour <= 23U && item.minute <= 59U && (item.daysMask & ~kAllDaysMask) == 0U;
}

// 固件使用 C++11，离线测试用 C++14 在编译期执行含循环的配置读写。
#if __cplusplus >= 201402L
#define CLOCK_ALARM_CONSTEXPR constexpr
#else
#define CLOCK_ALARM_CONSTEXPR inline
#endif

CLOCK_ALARM_CONSTEXPR bool isValidConfig(const AlarmConfig& cfg) {
  if (cfg.alarmCount > kMaxAlarms || cfg.chimeStartHour > 23U || cfg.chimeEndHour > 23U) return false;
  for (size_t i = 0; i < cfg.alarmCount; ++i) {
    if (!isValidItem(cfg.alarms[i])) return false;
  }
  return true;
}

/**
 * 旧版把全部预设都写进 NVS，只有对照原槽位才能辨认未改动的禁用项。
 * 例如 importLegacyAlarm(cfg, 1, prefs.getUInt("a1", UINT32_MAX))，按原顺序追加到 cfg。
 */
CLOCK_ALARM_CONSTEXPR void importLegacyAlarm(AlarmConfig& cfg, size_t slot, uint32_t packed) {
  constexpr uint32_t presets[] = {0x1F1E0700U, 0x00000800U, 0x00000C00U, 0x00001200U, 0x00001600U};
  if (slot >= 5 || cfg.alarmCount >= kMaxAlarms || packed == UINT32_MAX || packed == presets[slot]) return;
  cfg.alarms[cfg.alarmCount++] = {(packed & 1U) != 0, static_cast<uint8_t>(packed >> 8),
                                 static_cast<uint8_t>(packed >> 16), static_cast<uint8_t>(packed >> 24)};
}

// 用明确的字节布局保存报时和列表，避免直接持久化 bool 及结构体填充字节。
struct StoredConfig {
  uint8_t chimeEnabled, startHour, endHour, count;
  uint8_t alarms[kMaxAlarms][4];
};

/** 例如 encodeConfig(cfg) 只编码 cfg 中已创建的条目，缩短列表时不保留尾部数据。 */
CLOCK_ALARM_CONSTEXPR StoredConfig encodeConfig(const AlarmConfig& cfg) {
  StoredConfig stored{cfg.chimeEnabled, cfg.chimeStartHour, cfg.chimeEndHour, cfg.alarmCount, {}};
  for (size_t i = 0; i < cfg.alarmCount; ++i) {
    const AlarmItem& item = cfg.alarms[i];
    stored.alarms[i][0] = item.enabled;
    stored.alarms[i][1] = item.hour;
    stored.alarms[i][2] = item.minute;
    stored.alarms[i][3] = item.daysMask;
  }
  return stored;
}

/** 例如 decodeConfig(stored, cfg) 仅在整份 NVS 数据合法时替换 cfg，避免部分闹钟误响。 */
CLOCK_ALARM_CONSTEXPR bool decodeConfig(const StoredConfig& stored, AlarmConfig& cfg) {
  if (stored.count > kMaxAlarms || stored.chimeEnabled > 1) return false;
  AlarmConfig next;
  next.chimeEnabled = stored.chimeEnabled != 0;
  next.chimeStartHour = stored.startHour;
  next.chimeEndHour = stored.endHour;
  next.alarmCount = stored.count;
  for (size_t i = 0; i < stored.count; ++i) {
    const uint8_t* item = stored.alarms[i];
    if (item[0] > 1) return false;
    next.alarms[i] = {item[0] != 0, item[1], item[2], item[3]};
  }
  if (!isValidConfig(next)) return false;
  cfg = next;
  return true;
}

#undef CLOCK_ALARM_CONSTEXPR

inline void sanitizeConfig(AlarmConfig& cfg) {
  if (cfg.chimeStartHour > 23U) cfg.chimeStartHour = kDefaultChimeStartHour;
  if (cfg.chimeEndHour > 23U) cfg.chimeEndHour = kDefaultChimeEndHour;
  for (size_t i = 0; i < cfg.alarmCount; ++i) {
    if (cfg.alarms[i].hour > 23U) cfg.alarms[i].hour = 8U;
    if (cfg.alarms[i].minute > 59U) cfg.alarms[i].minute = 0U;
    cfg.alarms[i].daysMask &= kAllDaysMask;
  }
}

constexpr bool alarmMatches(const AlarmItem& item, const LocalClockTime& now) {
  return item.enabled && item.hour == now.hour && item.minute == now.minute &&
         (item.daysMask == 0U ||
          (item.daysMask & static_cast<uint8_t>(1U << tmWdayToMondayBit(now.tmWday))) != 0U);
}

/**
 * 功能：判定当前时刻是否需要触发闹钟或整点报时。
 *       闹钟与整点同时命中时只响闹钟，并同时推进整点防重键避免随后补响。
 */
inline EvalResult evaluateTick(const AlarmConfig& cfg,
                               const LocalClockTime& now,
                               const EvalTracker& tracker) {
  EvalResult res;
  res.nextAlarmMinuteKey = tracker.lastAlarmMinuteKey;
  res.nextChimeHourKey = tracker.lastChimeHourKey;

  if (!now.synced || now.hour > 23U || now.minute > 59U || now.second > 59U) {
    return res;
  }

  uint32_t minuteKey = makeMinuteKey(now);
  uint32_t hourKey = makeHourKey(now);

  if (now.second <= kTriggerSecondWindow && minuteKey != tracker.lastAlarmMinuteKey) {
    bool anyAlarm = false;
    for (size_t i = 0; i < cfg.alarmCount; ++i) {
      if (alarmMatches(cfg.alarms[i], now)) {
        anyAlarm = true;
        if (cfg.alarms[i].daysMask == 0U) {
          res.clearOnceMask[i] = true;
        }
      }
    }
    if (anyAlarm) {
      res.triggerAlarm = true;
      res.nextAlarmMinuteKey = minuteKey;
      // 同整点优先闹钟，消耗整点键防止闹钟结束后误补整点声
      if (now.minute == 0U) {
        res.nextChimeHourKey = hourKey;
      }
      return res;
    }
  }

  if (cfg.chimeEnabled && now.minute == 0U && now.second <= kTriggerSecondWindow &&
      hourKey != tracker.lastChimeHourKey &&
      isHourInChimeWindow(now.hour, cfg.chimeStartHour, cfg.chimeEndHour)) {
    res.triggerChime = true;
    res.nextChimeHourKey = hourKey;
  }
  return res;
}

}  // namespace clock_alarm

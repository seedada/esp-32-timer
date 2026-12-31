#pragma once
#include "ui/ui_types.h"

namespace ui {

// 固件编译采用 C++11，离线测试采用 C++14 在编译期直接执行调度与编解码。
#if __cplusplus >= 201402L
#define CLOCK_UI_CONSTEXPR constexpr
#else
#define CLOCK_UI_CONSTEXPR inline
#endif

constexpr uint16_t kMaxMinuteOfDay = 1439U;
constexpr uint32_t kScreenOffMinuteMask = 0x7FFUL;
constexpr uint8_t kScreenOffEndShift = 11U;
constexpr uint8_t kScreenOffEnabledShift = 22U;
constexpr uint32_t kScreenOffReservedMask = ~0x7FFFFFUL;

constexpr uint16_t clampMinutes(uint16_t value) {
  return value > kMaxMinuteOfDay ? kMaxMinuteOfDay : value;
}

constexpr uint16_t clampBrightness(uint16_t value) {
  return value < kMinSafeBrightness
             ? kMinSafeBrightness
             : (value > kMaxSafeBrightness ? kMaxSafeBrightness : value);
}

/**
 * 功能：判断时刻 nowMinutes 是否命中每日左闭右开区间 [startMinutes, endMinutes)。
 * 参数：startMinutes/endMinutes 为 0..1439 分钟；相等返回 false，start > end 表示跨午夜。
 * 用法：isInDailyWindow(1380, 420, 0) 返回 true（23:00–07:00 含 00:00）。
 */
CLOCK_UI_CONSTEXPR bool isInDailyWindow(uint16_t startMinutes,
                                        uint16_t endMinutes,
                                        uint16_t nowMinutes) {
  if (startMinutes > kMaxMinuteOfDay || endMinutes > kMaxMinuteOfDay ||
      startMinutes == endMinutes) {
    return false;
  }
  const uint16_t now = clampMinutes(nowMinutes);
  if (startMinutes < endMinutes) {
    return now >= startMinutes && now < endMinutes;
  }
  return now >= startMinutes || now < endMinutes;
}

CLOCK_UI_CONSTEXPR void resetScreenOffSchedule(UiConfig& cfg) {
  cfg.screenOffEnabled = kDefaultScreenOffEnabled;
  cfg.screenOffStartMinutes = kDefaultScreenOffStartMinutes;
  cfg.screenOffEndMinutes = kDefaultScreenOffEndMinutes;
}

/**
 * 功能：校验息屏起止时间与启用条件，避免跨键损坏或无效请求写入异常时段。
 * 参数：enabled 开关；startMinutes/endMinutes 分钟数。
 */
CLOCK_UI_CONSTEXPR bool isScreenOffScheduleValid(bool enabled,
                                                 uint16_t startMinutes,
                                                 uint16_t endMinutes) {
  if (startMinutes > kMaxMinuteOfDay || endMinutes > kMaxMinuteOfDay) {
    return false;
  }
  return !enabled || startMinutes != endMinutes;
}

/**
 * 功能：将配置参数钳制在合法与安全范围内（普通亮度下限 40，息屏异常仅重置息屏项）。
 * 参数：cfg 待规范化的配置结构体。
 */
CLOCK_UI_CONSTEXPR void sanitizeUiConfig(UiConfig& cfg) {
  cfg.lightStartMinutes = clampMinutes(cfg.lightStartMinutes);
  cfg.darkStartMinutes = clampMinutes(cfg.darkStartMinutes);
  cfg.dayBrightness = clampBrightness(cfg.dayBrightness);
  cfg.nightBrightness = clampBrightness(cfg.nightBrightness);
  if (!isScreenOffScheduleValid(cfg.screenOffEnabled,
                                cfg.screenOffStartMinutes,
                                cfg.screenOffEndMinutes)) {
    resetScreenOffSchedule(cfg);
  }
}

/**
 * 功能：将息屏开关与起止分钟打包进单个 uint32_t（低 11 位起点、11–21 位终点、22 位开关）。
 * 原因：NVS 单键写入可避免三次写入中途断电拼出意外息屏时段。
 */
CLOCK_UI_CONSTEXPR uint32_t packScreenOffSchedule(const UiConfig& cfg) {
  const uint32_t start = static_cast<uint32_t>(cfg.screenOffStartMinutes) & kScreenOffMinuteMask;
  const uint32_t end = static_cast<uint32_t>(cfg.screenOffEndMinutes) & kScreenOffMinuteMask;
  const uint32_t enabled = cfg.screenOffEnabled ? (1UL << kScreenOffEnabledShift) : 0UL;
  return start | (end << kScreenOffEndShift) | enabled;
}

/**
 * 功能：解包 NVS 中的 off_sched 键值；保留位异常、越界或启用同刻时禁用并恢复默认时段。
 * 参数：packed 从 NVS 读取的原始值；cfg 目标配置（仅修改息屏三项，不影响主题与亮度）。
 */
CLOCK_UI_CONSTEXPR bool unpackScreenOffSchedule(uint32_t packed, UiConfig& cfg) {
  if ((packed & kScreenOffReservedMask) != 0UL) {
    resetScreenOffSchedule(cfg);
    return false;
  }
  const uint16_t start = static_cast<uint16_t>(packed & kScreenOffMinuteMask);
  const uint16_t end = static_cast<uint16_t>((packed >> kScreenOffEndShift) & kScreenOffMinuteMask);
  const bool enabled = ((packed >> kScreenOffEnabledShift) & 1UL) != 0UL;
  if (!isScreenOffScheduleValid(enabled, start, end)) {
    resetScreenOffSchedule(cfg);
    return false;
  }
  cfg.screenOffEnabled = enabled;
  cfg.screenOffStartMinutes = start;
  cfg.screenOffEndMinutes = end;
  return true;
}

/**
 * 功能：解析当前时刻最终生效的浅色/深色主题（与前端 utils/appearance.ts 保持一致）。
 * 参数：cfg 持久化设置；timeSynced 是否完成校时；nowMinutes 当日分钟数 0..1439；
 *       previewActive/previewTheme 是否处于后台临时预览覆盖。
 */
CLOCK_UI_CONSTEXPR ThemeKind resolveEffectiveTheme(const UiConfig& cfg,
                                                   bool timeSynced,
                                                   uint16_t nowMinutes,
                                                   bool previewActive = false,
                                                   ThemeKind previewTheme = ThemeKind::Dark) {
  if (previewActive) {
    return previewTheme;
  }
  if (cfg.appearanceMode == AppearanceMode::Light) {
    return ThemeKind::Light;
  }
  if (cfg.appearanceMode == AppearanceMode::Dark) {
    return ThemeKind::Dark;
  }
  // 尚未校时或起止时刻相同无法划分区间时，沿用用户设定的兜底外观
  if (!timeSynced || cfg.lightStartMinutes == cfg.darkStartMinutes) {
    return cfg.fallbackTheme;
  }
  return isInDailyWindow(cfg.lightStartMinutes, cfg.darkStartMinutes, nowMinutes)
             ? ThemeKind::Light
             : ThemeKind::Dark;
}

/**
 * 功能：判断当前是否处于定时息屏生效状态（不含开关本身，仅表示此刻背光应关闭）。
 * 参数：cfg 持久化配置；timeSynced 是否已校时；nowMinutes 当日分钟；previewActive 是否在真机试看。
 */
CLOCK_UI_CONSTEXPR bool isScreenOffActive(const UiConfig& cfg,
                                          bool timeSynced,
                                          uint16_t nowMinutes,
                                          bool previewActive = false) {
  if (!cfg.screenOffEnabled || !timeSynced || previewActive) {
    return false;
  }
  return isInDailyWindow(cfg.screenOffStartMinutes, cfg.screenOffEndMinutes, nowMinutes);
}

/**
 * 功能：计算当前应写入 GPIO0 PWM 的背光占空比；仅运行时息屏允许输出 0。
 * 参数：effectiveTheme 当前生效外观；previewActive/previewBrightness 临时预览亮度覆盖；
 *       screenOff 当前是否执行定时息屏。
 */
CLOCK_UI_CONSTEXPR uint16_t resolveAppliedBrightness(const UiConfig& cfg,
                                                     ThemeKind effectiveTheme,
                                                     bool previewActive = false,
                                                     bool hasPreviewBrightness = false,
                                                     uint16_t previewBrightness = kDefaultDayBrightness,
                                                     bool screenOff = false) {
  if (previewActive && hasPreviewBrightness) {
    return clampBrightness(previewBrightness);
  }
  if (screenOff && !previewActive) {
    return 0U;
  }
  if (!cfg.autoBrightness) {
    return clampBrightness(cfg.dayBrightness);
  }
  return effectiveTheme == ThemeKind::Light ? clampBrightness(cfg.dayBrightness)
                                            : clampBrightness(cfg.nightBrightness);
}

/**
 * 功能：将 24 小时制小时映射为中文时段标签，供 12 小时制区分凌晨/上午/中午/下午/晚上。
 * 参数：hour 当日小时 0..23。
 */
const char* periodLabelForHour(uint8_t hour);

}  // namespace ui

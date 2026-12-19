#include "ui/ui_schedule.h"
#include <string.h>

namespace ui {

namespace {
uint16_t clampMinutes(uint16_t value) {
  return value > 1439U ? 1439U : value;
}

uint16_t clampBrightness(uint16_t value) {
  if (value < kMinSafeBrightness) {
    return kMinSafeBrightness;
  }
  if (value > kMaxSafeBrightness) {
    return kMaxSafeBrightness;
  }
  return value;
}
}  // namespace

const char* appearanceModeToString(AppearanceMode mode) {
  switch (mode) {
    case AppearanceMode::Light:
      return "light";
    case AppearanceMode::Dark:
      return "dark";
    case AppearanceMode::Auto:
    default:
      return "auto";
  }
}

bool parseAppearanceMode(const char* text, AppearanceMode& out) {
  if (!text) {
    return false;
  }
  if (strcmp(text, "auto") == 0) {
    out = AppearanceMode::Auto;
    return true;
  }
  if (strcmp(text, "light") == 0) {
    out = AppearanceMode::Light;
    return true;
  }
  if (strcmp(text, "dark") == 0) {
    out = AppearanceMode::Dark;
    return true;
  }
  return false;
}

const char* themeKindToString(ThemeKind theme) {
  return theme == ThemeKind::Light ? "light" : "dark";
}

bool parseThemeKind(const char* text, ThemeKind& out) {
  if (!text) {
    return false;
  }
  if (strcmp(text, "light") == 0) {
    out = ThemeKind::Light;
    return true;
  }
  if (strcmp(text, "dark") == 0) {
    out = ThemeKind::Dark;
    return true;
  }
  return false;
}

void sanitizeUiConfig(UiConfig& cfg) {
  cfg.lightStartMinutes = clampMinutes(cfg.lightStartMinutes);
  cfg.darkStartMinutes = clampMinutes(cfg.darkStartMinutes);
  cfg.dayBrightness = clampBrightness(cfg.dayBrightness);
  cfg.nightBrightness = clampBrightness(cfg.nightBrightness);
}

ThemeKind resolveEffectiveTheme(const UiConfig& cfg,
                                bool timeSynced,
                                uint16_t nowMinutes,
                                bool previewActive,
                                ThemeKind previewTheme) {
  if (previewActive) {
    return previewTheme;
  }
  if (cfg.appearanceMode == AppearanceMode::Light) {
    return ThemeKind::Light;
  }
  if (cfg.appearanceMode == AppearanceMode::Dark) {
    return ThemeKind::Dark;
  }
  // 尚未校时或起止时刻相同无法划分区间时，回退至用户设定的兜底外观
  if (!timeSynced || cfg.lightStartMinutes == cfg.darkStartMinutes) {
    return cfg.fallbackTheme;
  }
  uint16_t now = clampMinutes(nowMinutes);
  if (cfg.lightStartMinutes < cfg.darkStartMinutes) {
    return (now >= cfg.lightStartMinutes && now < cfg.darkStartMinutes) ? ThemeKind::Light
                                                                        : ThemeKind::Dark;
  }
  // 跨午夜区间（例如 22:00 切浅色、06:00 切深色）
  return (now >= cfg.lightStartMinutes || now < cfg.darkStartMinutes) ? ThemeKind::Light
                                                                      : ThemeKind::Dark;
}

const char* periodLabelForHour(uint8_t hour) {
  uint8_t h = hour % 24U;
  if (h < 5U) {
    return "凌晨";
  }
  if (h < 11U) {
    return "上午";
  }
  if (h < 13U) {
    return "中午";
  }
  if (h < 18U) {
    return "下午";
  }
  return "晚上";
}

uint16_t resolveAppliedBrightness(const UiConfig& cfg,
                                  ThemeKind effectiveTheme,
                                  bool previewActive,
                                  bool hasPreviewBrightness,
                                  uint16_t previewBrightness) {
  if (previewActive && hasPreviewBrightness) {
    return clampBrightness(previewBrightness);
  }
  if (!cfg.autoBrightness) {
    return clampBrightness(cfg.dayBrightness);
  }
  return effectiveTheme == ThemeKind::Light ? clampBrightness(cfg.dayBrightness)
                                            : clampBrightness(cfg.nightBrightness);
}

}  // namespace ui

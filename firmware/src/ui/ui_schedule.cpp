#include "ui/ui_schedule.h"
#include <string.h>

namespace ui {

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

}  // namespace ui

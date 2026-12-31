#include "ui/ui_config_store.h"
#include "ui/ui_schedule.h"
#include <Preferences.h>

namespace ui {

namespace {
constexpr const char* kNvsNamespace = "clock_v2_ui";
}  // namespace

bool UiConfigStore::load(UiConfig& out) const {
  out = UiConfig{};
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, true)) {
    return false;
  }

  uint8_t mode = prefs.getUChar("mode", static_cast<uint8_t>(out.appearanceMode));
  if (mode <= static_cast<uint8_t>(AppearanceMode::Dark)) {
    out.appearanceMode = static_cast<AppearanceMode>(mode);
  }
  out.lightStartMinutes = prefs.getUShort("light_min", out.lightStartMinutes);
  out.darkStartMinutes = prefs.getUShort("dark_min", out.darkStartMinutes);
  uint8_t fallback = prefs.getUChar("fallback", static_cast<uint8_t>(out.fallbackTheme));
  if (fallback <= static_cast<uint8_t>(ThemeKind::Dark)) {
    out.fallbackTheme = static_cast<ThemeKind>(fallback);
  }
  out.autoBrightness = prefs.getBool("auto_bl", out.autoBrightness);
  out.dayBrightness = prefs.getUShort("day_bl", out.dayBrightness);
  out.nightBrightness = prefs.getUShort("night_bl", out.nightBrightness);
  out.showSeconds = prefs.getBool("show_sec", out.showSeconds);
  out.use24Hour = prefs.getBool("use_24h", out.use24Hour);
  if (prefs.isKey("off_sched")) {
    // 保留位异常、越界或启用同刻时仅重置息屏项，不破坏已有主题与亮度。
    unpackScreenOffSchedule(prefs.getUInt("off_sched", 0UL), out);
  }
  prefs.end();

  sanitizeUiConfig(out);
  return true;
}

bool UiConfigStore::save(const UiConfig& rawCfg) const {
  UiConfig cfg = rawCfg;
  sanitizeUiConfig(cfg);

  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) {
    return false;
  }
  // 先校验原有各项写入返回值，最后写入单键 off_sched，避免中途失败留下半截状态。
  bool ok = prefs.putUChar("mode", static_cast<uint8_t>(cfg.appearanceMode)) == sizeof(uint8_t) &&
            prefs.putUShort("light_min", cfg.lightStartMinutes) == sizeof(uint16_t) &&
            prefs.putUShort("dark_min", cfg.darkStartMinutes) == sizeof(uint16_t) &&
            prefs.putUChar("fallback", static_cast<uint8_t>(cfg.fallbackTheme)) == sizeof(uint8_t) &&
            prefs.putBool("auto_bl", cfg.autoBrightness) == sizeof(bool) &&
            prefs.putUShort("day_bl", cfg.dayBrightness) == sizeof(uint16_t) &&
            prefs.putUShort("night_bl", cfg.nightBrightness) == sizeof(uint16_t) &&
            prefs.putBool("show_sec", cfg.showSeconds) == sizeof(bool) &&
            prefs.putBool("use_24h", cfg.use24Hour) == sizeof(bool);
  if (ok) {
    ok = prefs.putUInt("off_sched", packScreenOffSchedule(cfg)) == sizeof(uint32_t);
  }
  prefs.end();
  return ok;
}

}  // namespace ui

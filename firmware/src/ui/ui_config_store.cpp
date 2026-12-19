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
  prefs.putUChar("mode", static_cast<uint8_t>(cfg.appearanceMode));
  prefs.putUShort("light_min", cfg.lightStartMinutes);
  prefs.putUShort("dark_min", cfg.darkStartMinutes);
  prefs.putUChar("fallback", static_cast<uint8_t>(cfg.fallbackTheme));
  prefs.putBool("auto_bl", cfg.autoBrightness);
  prefs.putUShort("day_bl", cfg.dayBrightness);
  prefs.putUShort("night_bl", cfg.nightBrightness);
  prefs.putBool("show_sec", cfg.showSeconds);
  prefs.putBool("use_24h", cfg.use24Hour);
  prefs.end();
  return true;
}

}  // namespace ui

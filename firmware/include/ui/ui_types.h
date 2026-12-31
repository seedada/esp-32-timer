#pragma once
#include <stdint.h>
#include "ui/ui_theme_generated.h"

namespace ui {

/** 功能：用户选择的外观切换策略。 */
enum class AppearanceMode : uint8_t {
  Auto = 0,
  Light = 1,
  Dark = 2,
};

/** 功能：最终生效的浅色/深色外观。 */
enum class ThemeKind : uint8_t {
  Light = 0,
  Dark = 1,
};

/** 功能：与前端 WeatherIcon.vue 一一对应的动态矢量天气图标枚举。 */
enum class WeatherIconId : uint8_t {
  Pending = 0,
  Sunny,
  ClearNight,
  PartlyCloudy,
  Cloudy,
  Overcast,
  RainLight,
  RainHeavy,
  Thunderstorm,
  Snow,
  Fog,
  Windy,
};

constexpr bool kDefaultScreenOffEnabled = false;
constexpr uint16_t kDefaultScreenOffStartMinutes = 1380U;
constexpr uint16_t kDefaultScreenOffEndMinutes = 420U;

/** 功能：持久化于独立 NVS 命名空间 clock_v2_ui 的外观与时钟显示设置。 */
struct UiConfig {
  AppearanceMode appearanceMode = AppearanceMode::Auto;
  uint16_t lightStartMinutes = kDefaultLightStartMinutes;
  uint16_t darkStartMinutes = kDefaultDarkStartMinutes;
  ThemeKind fallbackTheme = kDefaultFallbackIsDark ? ThemeKind::Dark : ThemeKind::Light;
  bool autoBrightness = kDefaultAutoBrightness;
  uint16_t dayBrightness = kDefaultDayBrightness;
  uint16_t nightBrightness = kDefaultNightBrightness;
  bool showSeconds = kDefaultShowSeconds;
  bool use24Hour = kDefaultUse24Hour;
  bool screenOffEnabled = kDefaultScreenOffEnabled;
  uint16_t screenOffStartMinutes = kDefaultScreenOffStartMinutes;
  uint16_t screenOffEndMinutes = kDefaultScreenOffEndMinutes;
};

/** 功能：外观引擎实时解析结果，通过 GET /api/ui/config 返回给管理后台。 */
struct UiRuntimeState {
  ThemeKind resolvedTheme = ThemeKind::Dark;
  bool timeSynced = false;
  uint16_t currentMinutes = 0;
  uint16_t appliedBrightness = kDefaultDayBrightness;
  bool previewActive = false;
  uint16_t previewRemainingSeconds = 0;
  bool screenOff = false;
};

/** 功能：未来单日天气预报视图模型。 */
struct ForecastItem {
  char dayLabel[8] = "";
  WeatherIconId icon = WeatherIconId::Pending;
  int16_t lowC = 0;
  int16_t highC = 0;
  bool valid = false;
};

/**
 * 功能：屏幕渲染所需的完整只读数据快照。
 * 每项读数独立标记，组合模块的某一颗芯片失联时仍能显示另一颗的读数。
 */
struct ClockViewModel {
  bool timeSynced = false;
  uint8_t hour = 0;
  uint8_t minute = 0;
  uint8_t second = 0;
  uint16_t year = 0;
  uint8_t month = 0;
  uint8_t day = 0;
  uint8_t weekday = 0;  // 0=周日..6=周六
  uint32_t uptimeSeconds = 0;
  bool showSeconds = true;
  bool use24Hour = true;

  char locationText[40] = "待配网 · 天气时钟";
  char ipText[20] = "";
  bool wifiConnected = false;
  bool apMode = true;
  bool tfMounted = false;
  bool tfReadOnly = true;

  bool showQrOverlay = false;
  char apSsid[32] = "";
  char apIp[20] = "192.168.4.1";
  char qrPayload[64] = "";

  bool weatherValid = false;
  WeatherIconId weatherIcon = WeatherIconId::Pending;
  int16_t outdoorTempC = 0;
  char weatherText[32] = "待接入天气源";
  char weatherSubText[40] = "暂无数据";

  const char* sensorModel = "";
  bool sensorValid = false;
  bool hasIndoorTemp = false;
  bool hasIndoorHumidity = false;
  int indoorHumidityPct = 0;
  float indoorTempC = 0.0f;
  bool hasIndoorPressure = false;
  float indoorPressureKpa = 0.0f;

  ForecastItem forecast[3];
};

inline const ThemePalette& paletteFor(ThemeKind theme) {
  return theme == ThemeKind::Light ? kLightPalette : kDarkPalette;
}

const char* appearanceModeToString(AppearanceMode mode);
bool parseAppearanceMode(const char* text, AppearanceMode& out);
const char* themeKindToString(ThemeKind theme);
bool parseThemeKind(const char* text, ThemeKind& out);
const char* weatherIconToString(WeatherIconId icon);

}  // namespace ui

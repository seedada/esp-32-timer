// 由 firmware/tools/generate_ui_tokens.py 自动生成，请勿手工修改。
#pragma once
#include <stdint.h>

namespace ui {

/** 功能：描述屏幕上的圆角矩形区域（单位：逻辑像素）。 */
struct UiRect {
  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;
  int16_t r;
};

/** 功能：浅色/深色共用的 RGB565 配色表，由 design/ui_tokens.json 转换而来。 */
struct ThemePalette {
  uint16_t canvas;
  uint16_t card;
  uint16_t cardMuted;
  uint16_t textPrimary;
  uint16_t textSecondary;
  uint16_t accent;
  uint16_t warm;
  uint16_t cloud;
  uint16_t cloudShadow;
  uint16_t rain;
  uint16_t snow;
  uint16_t ok;
  uint16_t warn;
};

constexpr int16_t kScreenWidth = 480;
constexpr int16_t kScreenHeight = 320;
constexpr int16_t kLayoutPaddingX = 14;
constexpr int16_t kLayoutPaddingBottom = 12;
constexpr int16_t kLayoutGap = 12;

constexpr UiRect kTopBarRect{14, 8, 452, 22, 0};
constexpr UiRect kClockCardRect{14, 38, 276, 196, 16};
constexpr UiRect kWeatherCardRect{302, 38, 164, 196, 16};
constexpr UiRect kIndoorCardRect{14, 246, 170, 62, 12};
constexpr UiRect kForecastCardRect{196, 246, 270, 62, 12};

constexpr ThemePalette kLightPalette = {
  0xF7BF,  // canvas: #F2F4F8
  0xFFFF,  // card: #FFFFFF
  0xEF7E,  // cardMuted: #E8EDF5
  0x10E4,  // textPrimary: #141C24
  0x5B4F,  // textSecondary: #5C6B7A
  0x1B7E,  // accent: #1D6EF2
  0xEC41,  // warm: #E8890C
  0x9517,  // cloud: #94A3B8
  0xCEBC,  // cloudShadow: #CBD5E1
  0x231D,  // rain: #2563EB
  0x653F,  // snow: #60A5FA
  0x1388,  // ok: #157347
  0x9AC2,  // warn: #9A5B13
};

constexpr ThemePalette kDarkPalette = {
  0x08A3,  // canvas: #0F141A
  0x1905,  // card: #1A222C
  0x2167,  // cardMuted: #242F3D
  0xEF9E,  // textPrimary: #EEF2F6
  0x9517,  // textSecondary: #94A3B8
  0x653F,  // accent: #60A5FA
  0xF588,  // warm: #F5B041
  0xCEBC,  // cloud: #CBD5E1
  0x63B1,  // cloudShadow: #64748B
  0x653F,  // rain: #60A5FA
  0xE79F,  // snow: #E0F2FE
  0x4EF0,  // ok: #4ADE80
  0xFDE4,  // warn: #FBBF24
};

constexpr uint16_t kDefaultLightStartMinutes = 420;
constexpr uint16_t kDefaultDarkStartMinutes = 1140;
constexpr bool kDefaultFallbackIsDark = true;
constexpr bool kDefaultAutoBrightness = true;
constexpr uint16_t kDefaultDayBrightness = 1000;
constexpr uint16_t kDefaultNightBrightness = 260;
constexpr uint16_t kMinSafeBrightness = 40;
constexpr uint16_t kMaxSafeBrightness = 1023;
constexpr bool kDefaultShowSeconds = true;
constexpr bool kDefaultUse24Hour = true;

}  // namespace ui

#pragma once
#include "hardware/display_driver.h"
#include "ui/ui_types.h"

namespace ui {

/**
 * 功能：按 480x320 主从单页规范执行区域级差异重绘，适配无 PSRAM 的 ESP32。
 * 参数：begin() 绑定已完成背光与并口初始化的 DisplayDriver；render() 对比上次快照仅刷变化区域。
 * 原因：避免整屏 307KB 双缓冲导致内存耗尽，并防止并口屏周期性全屏清屏引发肉眼闪烁。
 */
class ClockRenderer {
 public:
  void begin(DisplayDriver& display);
  void render(const ClockViewModel& vm, ThemeKind theme, bool forceFull = false);

 private:
  void renderTopBar(const ClockViewModel& vm, ThemeKind theme, const ThemePalette& pal);
  void renderQrPairingView(const ClockViewModel& vm, const ThemePalette& pal);
  void renderClockCard(const ClockViewModel& vm, const ThemePalette& pal, bool fullCard);
  void renderSecondsOnly(const ClockViewModel& vm, const ThemePalette& pal);
  void renderWeatherCard(const ClockViewModel& vm, const ThemePalette& pal, bool fullCard);
  void renderWeatherLine(const char* text, int16_t centerY, int16_t height,
                         uint16_t color, uint16_t background, bool fullCard);
  void renderIndoorCard(const ClockViewModel& vm, const ThemePalette& pal, bool fullCard);
  void renderForecastCard(const ClockViewModel& vm, const ThemePalette& pal, bool fullCard);

  void loadFontExclusive(const uint8_t* fontData);
  void unloadCurrentFont();

  DisplayDriver* display_ = nullptr;
  ClockViewModel lastVm_{};
  ThemeKind lastTheme_ = ThemeKind::Dark;
  bool hasRendered_ = false;
  bool lastQrOverlay_ = false;
  bool hasSecBox_ = false;
  int16_t lastSecX_ = 0;
  int16_t lastSecBaselineY_ = 0;
  int16_t lastSecClearX_ = 0;
  int16_t lastSecClearY_ = 0;
  int16_t lastSecClearW_ = 0;
  int16_t lastSecClearH_ = 0;
  const uint8_t* activeFont_ = nullptr;
};

}  // namespace ui

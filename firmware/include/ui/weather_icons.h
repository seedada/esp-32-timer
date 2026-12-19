#pragma once
#include <TFT_eSPI.h>
#include "ui/ui_types.h"

namespace ui {

/**
 * 功能：使用抗锯齿几何图元动态绘制多层彩色天气图标，背景透明并适配浅色/深色主题。
 * 参数：tft 目标屏幕实例；icon 图标枚举；cx/cy 中心坐标；size 外接正方形边长；
 *       pal 当前配色表；bgColor 所在卡片或画布底色（用于抗锯齿边缘融合）。
 */
void drawWeatherIcon(TFT_eSPI& tft,
                     WeatherIconId icon,
                     int16_t cx,
                     int16_t cy,
                     int16_t size,
                     const ThemePalette& pal,
                     uint16_t bgColor);

/** 功能：在顶部状态条绘制 Wi-Fi 信号格图标。 */
void drawStatusWifiIcon(TFT_eSPI& tft,
                        int16_t x,
                        int16_t y,
                        bool connected,
                        bool apMode,
                        const ThemePalette& pal,
                        uint16_t bgColor);

/** 功能：在顶部状态条绘制 TF 卡小图标。 */
void drawStatusTfIcon(TFT_eSPI& tft,
                      int16_t x,
                      int16_t y,
                      bool mounted,
                      const ThemePalette& pal,
                      uint16_t bgColor);

/** 功能：在顶部状态条绘制当前外观（太阳 / 月亮）徽章图标。 */
void drawStatusModeIcon(TFT_eSPI& tft,
                        int16_t cx,
                        int16_t cy,
                        ThemeKind theme,
                        const ThemePalette& pal,
                        uint16_t bgColor);

}  // namespace ui

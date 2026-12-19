#include "ui/weather_icons.h"
#include <math.h>

namespace ui {

namespace {
constexpr float kPi = 3.14159265f;

void drawSunShape(TFT_eSPI& tft,
                  float cx,
                  float cy,
                  float r,
                  uint16_t color,
                  uint16_t bgColor,
                  bool withRays) {
  int16_t coreR = static_cast<int16_t>(roundf(r));
  if (coreR < 2) coreR = 2;
  tft.fillSmoothCircle(static_cast<int32_t>(cx), static_cast<int32_t>(cy), coreR, color, bgColor);
  if (!withRays) {
    return;
  }
  float inner = r * 1.42f;
  float outer = r * 1.92f;
  float stroke = r * 0.24f;
  if (stroke < 1.5f) stroke = 1.5f;
  for (int i = 0; i < 8; ++i) {
    float angle = i * (kPi / 4.0f);
    float dx = cosf(angle);
    float dy = sinf(angle);
    tft.drawWideLine(cx + dx * inner,
                     cy + dy * inner,
                     cx + dx * outer,
                     cy + dy * outer,
                     stroke,
                     color,
                     bgColor);
  }
}

void drawMoonShape(TFT_eSPI& tft,
                   int16_t cx,
                   int16_t cy,
                   int16_t r,
                   uint16_t moonColor,
                   uint16_t bgColor) {
  tft.fillSmoothCircle(cx, cy, r, moonColor, bgColor);
  int16_t cutOffset = r / 2;
  int16_t cutR = static_cast<int16_t>(r * 0.86f);
  tft.fillSmoothCircle(cx + cutOffset, cy - r / 3, cutR, bgColor, moonColor);
  if (r >= 10) {
    tft.fillSmoothCircle(cx + r - 2, cy - r + 4, 2, moonColor, bgColor);
    tft.fillSmoothCircle(cx + r + 3, cy - r / 4, 1, moonColor, bgColor);
  }
}

void drawCloudShape(TFT_eSPI& tft,
                    int16_t cx,
                    int16_t cy,
                    int16_t w,
                    uint16_t color,
                    uint16_t bgColor) {
  int16_t baseH = w * 30 / 100;
  if (baseH < 4) baseH = 4;
  int16_t baseY = cy + w * 14 / 100 - baseH / 2;
  tft.fillSmoothRoundRect(cx - w / 2, baseY, w, baseH, baseH / 2, color, bgColor);
  int16_t leftR = w * 22 / 100;
  int16_t mainR = w * 28 / 100;
  int16_t rightR = w * 19 / 100;
  tft.fillSmoothCircle(cx - w * 22 / 100, baseY + 1, leftR, color, bgColor);
  tft.fillSmoothCircle(cx - w * 2 / 100, baseY - w * 10 / 100, mainR, color, bgColor);
  tft.fillSmoothCircle(cx + w * 24 / 100, baseY + 2, rightR, color, bgColor);
}

void drawRainDrops(TFT_eSPI& tft,
                   int16_t cx,
                   int16_t yStart,
                   int16_t spanW,
                   int16_t len,
                   uint8_t count,
                   uint16_t color,
                   uint16_t bgColor,
                   float width) {
  if (count == 0) return;
  for (uint8_t i = 0; i < count; ++i) {
    float frac = count == 1 ? 0.5f : static_cast<float>(i) / static_cast<float>(count - 1);
    float x0 = cx - spanW / 2.0f + spanW * frac;
    float y0 = static_cast<float>(yStart + (i % 2) * 3);
    tft.drawWideLine(x0, y0, x0 - len * 0.35f, y0 + len, width, color, bgColor);
  }
}

void drawLightningBolt(TFT_eSPI& tft,
                       int16_t cx,
                       int16_t topY,
                       int16_t h,
                       uint16_t color) {
  int16_t midY = topY + h * 48 / 100;
  int16_t w = h * 42 / 100;
  tft.fillTriangle(cx + w / 5, topY, cx - w / 2, midY, cx + w / 10, midY, color);
  tft.fillTriangle(cx - w / 10, midY - 2, cx + w / 2, midY - 2, cx - w / 3, topY + h, color);
}

}  // namespace

void drawWeatherIcon(TFT_eSPI& tft,
                     WeatherIconId icon,
                     int16_t cx,
                     int16_t cy,
                     int16_t size,
                     const ThemePalette& pal,
                     uint16_t bgColor) {
  int16_t s = size < 14 ? 14 : size;
  int16_t cloudW = s * 78 / 100;
  int16_t stroke = s >= 40 ? 3 : 2;

  switch (icon) {
    case WeatherIconId::Sunny:
      drawSunShape(tft, cx, cy, s * 0.24f, pal.warm, bgColor, true);
      break;

    case WeatherIconId::ClearNight:
      drawMoonShape(tft, cx - s / 16, cy + s / 16, s * 28 / 100, pal.accent, bgColor);
      break;

    case WeatherIconId::PartlyCloudy:
      drawSunShape(tft, cx + s * 0.16f, cy - s * 0.15f, s * 0.17f, pal.warm, bgColor, s >= 32);
      drawCloudShape(tft, cx - s * 0.06f, cy + s * 0.08f, cloudW * 92 / 100, pal.cloud, bgColor);
      break;

    case WeatherIconId::Cloudy:
      drawCloudShape(tft, cx + s * 0.12f, cy - s * 0.08f, cloudW * 74 / 100, pal.cloudShadow, bgColor);
      drawCloudShape(tft, cx - s * 0.06f, cy + s * 0.08f, cloudW * 94 / 100, pal.cloud, bgColor);
      break;

    case WeatherIconId::Overcast:
      drawCloudShape(tft, cx, cy, cloudW, pal.cloudShadow, bgColor);
      break;

    case WeatherIconId::RainLight:
      drawCloudShape(tft, cx, cy - s * 0.10f, cloudW * 92 / 100, pal.cloud, bgColor);
      drawRainDrops(tft, cx, cy + s * 0.20f, s * 42 / 100, s * 18 / 100, 3, pal.rain, bgColor, stroke);
      break;

    case WeatherIconId::RainHeavy:
      drawCloudShape(tft, cx, cy - s * 0.13f, cloudW * 96 / 100, pal.cloudShadow, bgColor);
      drawRainDrops(tft, cx, cy + s * 0.17f, s * 52 / 100, s * 23 / 100, 4, pal.rain, bgColor, stroke);
      break;

    case WeatherIconId::Thunderstorm:
      drawCloudShape(tft, cx, cy - s * 0.14f, cloudW * 96 / 100, pal.cloudShadow, bgColor);
      drawLightningBolt(tft, cx, cy + s * 0.08f, s * 36 / 100, pal.warm);
      if (s >= 32) {
        drawRainDrops(tft, cx - s * 0.26f, cy + s * 0.20f, 6, s * 14 / 100, 1, pal.rain, bgColor, 2.0f);
        drawRainDrops(tft, cx + s * 0.26f, cy + s * 0.20f, 6, s * 14 / 100, 1, pal.rain, bgColor, 2.0f);
      }
      break;

    case WeatherIconId::Snow:
      drawCloudShape(tft, cx, cy - s * 0.12f, cloudW * 92 / 100, pal.cloud, bgColor);
      {
        int16_t dotR = s >= 40 ? 3 : 2;
        int16_t baseY = cy + s * 24 / 100;
        tft.fillSmoothCircle(cx - s * 20 / 100, baseY, dotR, pal.snow, bgColor);
        tft.fillSmoothCircle(cx, baseY + s * 10 / 100, dotR, pal.snow, bgColor);
        tft.fillSmoothCircle(cx + s * 20 / 100, baseY, dotR, pal.snow, bgColor);
      }
      break;

    case WeatherIconId::Fog:
      drawCloudShape(tft, cx, cy - s * 0.14f, cloudW * 84 / 100, pal.cloudShadow, bgColor);
      {
        float lineW = s >= 40 ? 3.5f : 2.0f;
        int16_t y1 = cy + s * 14 / 100;
        int16_t y2 = cy + s * 28 / 100;
        tft.drawWideLine(cx - s * 0.30f, y1, cx + s * 0.30f, y1, lineW, pal.textSecondary, bgColor);
        tft.drawWideLine(cx - s * 0.22f, y2, cx + s * 0.22f, y2, lineW, pal.textSecondary, bgColor);
      }
      break;

    case WeatherIconId::Windy:
      {
        float lineW = s >= 40 ? 3.2f : 2.0f;
        int16_t y1 = cy - s * 12 / 100;
        int16_t y2 = cy + s * 6 / 100;
        int16_t y3 = cy + s * 22 / 100;
        tft.drawWideLine(cx - s * 0.34f, y1, cx + s * 0.22f, y1, lineW, pal.accent, bgColor);
        tft.drawWideLine(cx - s * 0.26f, y2, cx + s * 0.34f, y2, lineW, pal.cloud, bgColor);
        tft.drawWideLine(cx - s * 0.30f, y3, cx + s * 0.14f, y3, lineW, pal.textSecondary, bgColor);
      }
      break;

    case WeatherIconId::Pending:
    default:
      drawCloudShape(tft, cx, cy - s * 0.04f, cloudW * 86 / 100, pal.cardMuted, bgColor);
      tft.fillSmoothCircle(cx - s * 14 / 100, cy + s * 20 / 100, s >= 40 ? 3 : 2, pal.textSecondary, bgColor);
      tft.fillSmoothCircle(cx, cy + s * 20 / 100, s >= 40 ? 3 : 2, pal.textSecondary, bgColor);
      tft.fillSmoothCircle(cx + s * 14 / 100, cy + s * 20 / 100, s >= 40 ? 3 : 2, pal.textSecondary, bgColor);
      break;
  }
}

void drawStatusWifiIcon(TFT_eSPI& tft,
                        int16_t x,
                        int16_t y,
                        bool connected,
                        bool apMode,
                        const ThemePalette& pal,
                        uint16_t bgColor) {
  uint16_t color = connected ? pal.ok : (apMode ? pal.accent : pal.textSecondary);
  tft.fillSmoothRoundRect(x, y + 9, 3, 5, 1, color, bgColor);
  tft.fillSmoothRoundRect(x + 5, y + 5, 3, 9, 1, color, bgColor);
  tft.fillSmoothRoundRect(x + 10, y + 1, 3, 13, 1, (connected || apMode) ? color : pal.cardMuted, bgColor);
}

void drawStatusTfIcon(TFT_eSPI& tft,
                      int16_t x,
                      int16_t y,
                      bool mounted,
                      const ThemePalette& pal,
                      uint16_t bgColor) {
  uint16_t color = mounted ? pal.ok : pal.cardMuted;
  tft.fillSmoothRoundRect(x, y + 1, 11, 13, 2, color, bgColor);
  tft.fillRect(x + 2, y + 3, 2, 3, bgColor);
  tft.fillRect(x + 5, y + 3, 2, 3, bgColor);
}

void drawStatusModeIcon(TFT_eSPI& tft,
                        int16_t cx,
                        int16_t cy,
                        ThemeKind theme,
                        const ThemePalette& pal,
                        uint16_t bgColor) {
  if (theme == ThemeKind::Light) {
    drawSunShape(tft, cx, cy, 4.0f, pal.warm, bgColor, true);
  } else {
    drawMoonShape(tft, cx - 1, cy + 1, 6, pal.accent, bgColor);
  }
}

}  // namespace ui

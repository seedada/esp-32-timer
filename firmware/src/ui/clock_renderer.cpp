#include "ui/clock_renderer.h"
#include "net/qr_encoder.h"
#include "ui/ui_fonts.h"
#include "ui/ui_schedule.h"
#include "ui/weather_icons.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
const char* kWeekdayNames[7] = {
    "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};

void formatUptime(uint32_t seconds, char* buf, size_t len) {
  uint32_t h = seconds / 3600UL;
  uint32_t m = (seconds % 3600UL) / 60UL;
  uint32_t s = seconds % 60UL;
  snprintf(buf, len, "%02lu:%02lu:%02lu",
           static_cast<unsigned long>(h),
           static_cast<unsigned long>(m),
           static_cast<unsigned long>(s));
}

bool forecastEqual(const ForecastItem& a, const ForecastItem& b) {
  return a.valid == b.valid && a.icon == b.icon && a.lowC == b.lowC && a.highC == b.highC &&
         strcmp(a.dayLabel, b.dayLabel) == 0;
}

bool equalWithTolerance(float a, float b, float eps) {
  float diff = a - b;
  return (diff < 0 ? -diff : diff) < eps;
}
}  // namespace

void ClockRenderer::begin(DisplayDriver& display) {
  display_ = &display;
  hasRendered_ = false;
  activeFont_ = nullptr;
}

void ClockRenderer::loadFontExclusive(const uint8_t* fontData) {
  if (!display_ || activeFont_ == fontData) {
    return;
  }
  TFT_eSPI& tft = display_->tft();
  if (activeFont_ != nullptr) {
    tft.unloadFont();
  }
  tft.loadFont(fontData);
  activeFont_ = fontData;
}

void ClockRenderer::unloadCurrentFont() {
  if (display_ && activeFont_ != nullptr) {
    display_->tft().unloadFont();
    activeFont_ = nullptr;
  }
}

void ClockRenderer::render(const ClockViewModel& vm, ThemeKind theme, bool forceFull) {
  if (!display_ || !display_->ready()) {
    return;
  }
  TFT_eSPI& tft = display_->tft();
  const ThemePalette& pal = paletteFor(theme);
  bool modeChanged = (vm.showQrOverlay != lastQrOverlay_);
  bool needFull = forceFull || !hasRendered_ || (theme != lastTheme_) || modeChanged;

  if (vm.showQrOverlay) {
    bool qrPayloadChanged = strcmp(vm.qrPayload, lastVm_.qrPayload) != 0;
    bool indoorChanged = (vm.sensorValid != lastVm_.sensorValid) ||
                         (vm.hasIndoorPressure != lastVm_.hasIndoorPressure) ||
                         !equalWithTolerance(vm.indoorTempC, lastVm_.indoorTempC, 0.05f) ||
                         !equalWithTolerance(vm.indoorPressureKpa, lastVm_.indoorPressureKpa, 0.02f);
    if (needFull || qrPayloadChanged) {
      tft.fillScreen(pal.canvas);
      renderTopBar(vm, theme, pal);
      renderQrPairingView(vm, pal);
      renderIndoorCard(vm, pal, true);
    } else if (indoorChanged) {
      renderIndoorCard(vm, pal, false);
    }
    unloadCurrentFont();
    lastVm_ = vm;
    lastTheme_ = theme;
    lastQrOverlay_ = true;
    hasRendered_ = true;
    return;
  }

  if (needFull) {
    tft.fillScreen(pal.canvas);
    renderTopBar(vm, theme, pal);
    renderClockCard(vm, pal, true);
    renderWeatherCard(vm, pal);
    renderIndoorCard(vm, pal, true);
    renderForecastCard(vm, pal);
    unloadCurrentFont();
    lastVm_ = vm;
    lastTheme_ = theme;
    lastQrOverlay_ = false;
    hasRendered_ = true;
    return;
  }

  bool topChanged = (vm.wifiConnected != lastVm_.wifiConnected) ||
                    (vm.apMode != lastVm_.apMode) ||
                    (vm.tfMounted != lastVm_.tfMounted) ||
                    (strcmp(vm.locationText, lastVm_.locationText) != 0) ||
                    (strcmp(vm.ipText, lastVm_.ipText) != 0);
  if (topChanged) {
    renderTopBar(vm, theme, pal);
  }

  bool clockFullChanged = (vm.timeSynced != lastVm_.timeSynced) ||
                          (vm.hour != lastVm_.hour) ||
                          (vm.minute != lastVm_.minute) ||
                          (vm.showSeconds != lastVm_.showSeconds) ||
                          (vm.use24Hour != lastVm_.use24Hour) ||
                          (vm.day != lastVm_.day) ||
                          (!vm.timeSynced && vm.uptimeSeconds != lastVm_.uptimeSeconds);
  if (clockFullChanged) {
    renderClockCard(vm, pal, false);
  } else if (vm.timeSynced && vm.showSeconds && vm.second != lastVm_.second && hasSecBox_) {
    // 仅秒数变化时只加载轻量数字字库 font_40 局部擦写，避免每秒反复 malloc/free 6.9KB 中文字库
    renderSecondsOnly(vm, pal);
  }

  bool weatherChanged = (vm.weatherValid != lastVm_.weatherValid) ||
                        (vm.weatherIcon != lastVm_.weatherIcon) ||
                        (vm.outdoorTempC != lastVm_.outdoorTempC) ||
                        (strcmp(vm.weatherText, lastVm_.weatherText) != 0) ||
                        (strcmp(vm.weatherSubText, lastVm_.weatherSubText) != 0);
  if (weatherChanged) {
    renderWeatherCard(vm, pal);
  }

  bool indoorChanged = (vm.sensorValid != lastVm_.sensorValid) ||
                       (vm.hasIndoorPressure != lastVm_.hasIndoorPressure) ||
                       !equalWithTolerance(vm.indoorTempC, lastVm_.indoorTempC, 0.05f) ||
                       !equalWithTolerance(vm.indoorPressureKpa, lastVm_.indoorPressureKpa, 0.02f);
  if (indoorChanged) {
    renderIndoorCard(vm, pal, false);
  }

  bool forecastChanged = false;
  for (int i = 0; i < 3; ++i) {
    if (!forecastEqual(vm.forecast[i], lastVm_.forecast[i])) {
      forecastChanged = true;
      break;
    }
  }
  if (forecastChanged) {
    renderForecastCard(vm, pal);
  }

  unloadCurrentFont();
  lastVm_ = vm;
  lastTheme_ = theme;
  lastQrOverlay_ = false;
}

void ClockRenderer::renderQrPairingView(const ClockViewModel& vm, const ThemePalette& pal) {
  TFT_eSPI& tft = display_->tft();
  // 二维码区域在深浅主题下始终保持纯白底黑码，确保手机相机秒扫
  constexpr int16_t kQrCardX = 14;
  constexpr int16_t kQrCardY = 38;
  constexpr int16_t kQrCardS = 196;
  tft.fillSmoothRoundRect(kQrCardX, kQrCardY, kQrCardS, kQrCardS, 16, TFT_WHITE, pal.canvas);

  net::QrMatrix qr;
  if (qr.encode(vm.qrPayload) && qr.size() > 0) {
    int16_t maxDraw = kQrCardS - 32;
    int16_t modPx = maxDraw / qr.size();
    if (modPx < 3) modPx = 3;
    int16_t qrDrawSize = modPx * qr.size();
    int16_t ox = kQrCardX + (kQrCardS - qrDrawSize) / 2;
    int16_t oy = kQrCardY + (kQrCardS - qrDrawSize) / 2;
    for (uint8_t y = 0; y < qr.size(); ++y) {
      for (uint8_t x = 0; x < qr.size(); ++x) {
        if (qr.isDark(x, y)) {
          tft.fillRect(ox + x * modPx, oy + y * modPx, modPx, modPx, TFT_BLACK);
        }
      }
    }
  }

  constexpr int16_t kGuideX = 222;
  constexpr int16_t kGuideY = 38;
  constexpr int16_t kGuideW = 244;
  constexpr int16_t kGuideH = 196;
  tft.fillSmoothRoundRect(kGuideX, kGuideY, kGuideW, kGuideH, 16, pal.card, pal.canvas);

  loadFontExclusive(kFontUiZh());
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(pal.textPrimary, pal.card);
  tft.drawString("扫码配网", kGuideX + 18, kGuideY + 20);

  tft.setTextColor(pal.accent, pal.card);
  tft.drawString(vm.apSsid[0] ? vm.apSsid : "WeatherClock", kGuideX + 18, kGuideY + 52);

  tft.setTextColor(pal.textSecondary, pal.card);
  tft.drawString("1. 相机扫码连开放热点", kGuideX + 18, kGuideY + 90);
  tft.drawString(String("2. 访问 http://") + vm.apIp, kGuideX + 18, kGuideY + 120);
  tft.drawString("3. 选择家庭 Wi-Fi 保存", kGuideX + 18, kGuideY + 150);

  const UiRect& fc = kForecastCardRect;
  tft.fillSmoothRoundRect(fc.x, fc.y, fc.w, fc.h, fc.r, pal.card, pal.canvas);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(pal.textSecondary, pal.card);
  tft.drawString("开放热点 · 联网后自动关闭", fc.x + fc.w / 2, fc.y + fc.h / 2);
}

void ClockRenderer::renderTopBar(const ClockViewModel& vm, ThemeKind theme, const ThemePalette& pal) {
  TFT_eSPI& tft = display_->tft();
  const UiRect& r = kTopBarRect;
  tft.fillRect(0, 0, kScreenWidth, r.y + r.h + 4, pal.canvas);

  loadFontExclusive(kFontUiZh());
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(pal.textSecondary, pal.canvas);
  tft.drawString(vm.locationText, r.x + 2, r.y + r.h / 2);

  int16_t rightX = r.x + r.w;
  if (vm.ipText[0]) {
    // 固定锚定在左侧最远图标（TF 卡）之前，避免插拔卡导致 IP 跳动
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(pal.textSecondary, pal.canvas);
    tft.drawString(vm.ipText, rightX - 76, r.y + r.h / 2);
  }
  // 右侧依次排布：外观徽章、Wi-Fi 信号、TF 卡小标
  drawStatusModeIcon(tft, rightX - 10, r.y + r.h / 2, theme, pal, pal.canvas);
  drawStatusWifiIcon(tft, rightX - 42, r.y + 4, vm.wifiConnected, vm.apMode, pal, pal.canvas);
  if (vm.tfMounted) {
    drawStatusTfIcon(tft, rightX - 64, r.y + 4, true, pal, pal.canvas);
  }
}

void ClockRenderer::renderClockCard(const ClockViewModel& vm, const ThemePalette& pal, bool fullCard) {
  TFT_eSPI& tft = display_->tft();
  const UiRect& r = kClockCardRect;
  if (fullCard) {
    tft.fillSmoothRoundRect(r.x, r.y, r.w, r.h, r.r, pal.card, pal.canvas);
  } else {
    // 例如 04:44:11 定位后局刷到 59，旧秒数会越过原来的 12px 右边距。
    // 右侧只留 6px，覆盖最宽秒数，同时避开上下圆角，不重画整张卡片。
    tft.fillRect(r.x + 12, r.y + 14, r.w - 18, r.h - 26, pal.card);
  }

  char timeBuf[8];
  char secBuf[8];
  char dateBuf[48];
  const char* periodLabel = "";

  if (vm.timeSynced) {
    uint8_t displayHour = vm.hour;
    if (!vm.use24Hour) {
      displayHour = vm.hour % 12;
      if (displayHour == 0) displayHour = 12;
      periodLabel = periodLabelForHour(vm.hour);
      snprintf(timeBuf, sizeof(timeBuf), "%u:%02u", displayHour, vm.minute);
    } else {
      snprintf(timeBuf, sizeof(timeBuf), "%02u:%02u", displayHour, vm.minute);
    }
    snprintf(secBuf, sizeof(secBuf), "%02u", vm.second);
    uint8_t wd = vm.weekday < 7 ? vm.weekday : 0;
    snprintf(dateBuf, sizeof(dateBuf), "%u月%u日  %s", vm.month, vm.day, kWeekdayNames[wd]);
  } else {
    strcpy(timeBuf, "--:--");
    secBuf[0] = '\0';
    char upBuf[16];
    formatUptime(vm.uptimeSeconds, upBuf, sizeof(upBuf));
    snprintf(dateBuf, sizeof(dateBuf), "等待校时 · 运行 %s", upBuf);
  }

  // 按实际文字宽度动态计算“时分 + 秒数”复合块的水平起点，确保短时间（如 2:36）与日期严格同轴居中
  bool drawSideSeconds = vm.showSeconds && vm.timeSynced;
  bool hasPeriod = periodLabel[0] != '\0';
  int16_t timeCenterY = hasPeriod ? (r.y + 96) : (r.y + 88);
  int16_t secBaselineY = timeCenterY + 26;
  int16_t centerX = r.x + r.w / 2;

  loadFontExclusive(kFontClock80());
  int16_t timeWidth = tft.textWidth(timeBuf);
  int16_t secWidth = 0;
  constexpr int16_t kSecGap = 8;
  if (drawSideSeconds) {
    loadFontExclusive(kFontSub40());
    secWidth = tft.textWidth(secBuf);
  }
  int16_t groupWidth = drawSideSeconds ? (timeWidth + kSecGap + secWidth) : timeWidth;
  int16_t groupStartX = centerX - groupWidth / 2;

  if (hasPeriod) {
    // 12 小时制时段标识做成居中圆角小胶囊，避免挤占秒数列或拉偏主时间重心
    constexpr int16_t kPillW = 56;
    constexpr int16_t kPillH = 26;
    int16_t pillX = centerX - kPillW / 2;
    int16_t pillY = r.y + 20;
    tft.fillSmoothRoundRect(pillX, pillY, kPillW, kPillH, kPillH / 2, pal.cardMuted, pal.card);
    loadFontExclusive(kFontUiZh());
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(pal.textSecondary, pal.cardMuted);
    tft.drawString(periodLabel, centerX, pillY + kPillH / 2);
  }

  loadFontExclusive(kFontClock80());
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(pal.textPrimary, pal.card);
  tft.drawString(timeBuf, groupStartX, timeCenterY);

  if (drawSideSeconds) {
    loadFontExclusive(kFontSub40());
    tft.setTextDatum(BL_DATUM);
    tft.setTextColor(pal.textSecondary, pal.card);
    int16_t secX = groupStartX + timeWidth + kSecGap;
    tft.drawString(secBuf, secX, secBaselineY);
    hasSecBox_ = true;
    lastSecX_ = secX;
    lastSecBaselineY_ = secBaselineY;
    lastSecClearX_ = secX - 2;
    lastSecClearY_ = secBaselineY - 38;
    // 用两位数字的最大安全宽度擦除，防止 "11" 切到 "58" 时右侧残留像素
    lastSecClearW_ = 48;
    lastSecClearH_ = 42;
  } else {
    hasSecBox_ = false;
  }

  loadFontExclusive(kFontUiZh());
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(pal.textSecondary, pal.card);
  tft.drawString(dateBuf, centerX, r.y + (hasPeriod ? 162 : 160));
}

void ClockRenderer::renderSecondsOnly(const ClockViewModel& vm, const ThemePalette& pal) {
  TFT_eSPI& tft = display_->tft();
  char secBuf[8];
  snprintf(secBuf, sizeof(secBuf), "%02u", vm.second);
  tft.fillRect(lastSecClearX_, lastSecClearY_, lastSecClearW_, lastSecClearH_, pal.card);
  loadFontExclusive(kFontSub40());
  tft.setTextDatum(BL_DATUM);
  tft.setTextColor(pal.textSecondary, pal.card);
  tft.drawString(secBuf, lastSecX_, lastSecBaselineY_);
}

void ClockRenderer::renderWeatherCard(const ClockViewModel& vm, const ThemePalette& pal) {
  TFT_eSPI& tft = display_->tft();
  const UiRect& r = kWeatherCardRect;
  tft.fillSmoothRoundRect(r.x, r.y, r.w, r.h, r.r, pal.card, pal.canvas);

  int16_t cx = r.x + r.w / 2;
  drawWeatherIcon(tft, vm.weatherIcon, cx, r.y + 52, 62, pal, pal.card);

  char tempBuf[16];
  if (vm.weatherValid) {
    snprintf(tempBuf, sizeof(tempBuf), "%d°", static_cast<int>(vm.outdoorTempC));
  } else {
    strcpy(tempBuf, "--°");
  }
  loadFontExclusive(kFontSub40());
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(pal.textPrimary, pal.card);
  tft.drawString(tempBuf, cx, r.y + 116);

  loadFontExclusive(kFontUiZh());
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(vm.weatherValid ? pal.textPrimary : pal.textSecondary, pal.card);
  tft.drawString(vm.weatherText, cx, r.y + 150);

  tft.setTextColor(pal.textSecondary, pal.card);
  tft.drawString(vm.weatherSubText, cx, r.y + 174);
}

void ClockRenderer::renderIndoorCard(const ClockViewModel& vm, const ThemePalette& pal, bool fullCard) {
  TFT_eSPI& tft = display_->tft();
  const UiRect& r = kIndoorCardRect;
  if (fullCard) {
    tft.fillSmoothRoundRect(r.x, r.y, r.w, r.h, r.r, pal.card, pal.canvas);
    loadFontExclusive(kFontUiZh());
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(pal.textSecondary, pal.card);
    tft.drawString("室内 · BMP280", r.x + 12, r.y + 9);
  } else {
    tft.fillRect(r.x + 10, r.y + 28, r.w - 20, r.h - 34, pal.card);
  }

  // 严格只渲染 BMP280 真实存在的温度与气压，绝不显示虚构室内湿度（142px 稳妥居中于 170px 卡）
  char valueBuf[40];
  if (vm.sensorValid) {
    if (vm.hasIndoorPressure) {
      snprintf(valueBuf, sizeof(valueBuf), "%.1f°  %.1fkPa", vm.indoorTempC, vm.indoorPressureKpa);
    } else {
      snprintf(valueBuf, sizeof(valueBuf), "%.1f°C", vm.indoorTempC);
    }
  } else {
    strcpy(valueBuf, "--°C  未检测到");
  }

  loadFontExclusive(kFontUiZh());
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(vm.sensorValid ? pal.textPrimary : pal.textSecondary, pal.card);
  tft.drawString(valueBuf, r.x + r.w / 2, r.y + 44);
}

void ClockRenderer::renderForecastCard(const ClockViewModel& vm, const ThemePalette& pal) {
  TFT_eSPI& tft = display_->tft();
  const UiRect& r = kForecastCardRect;
  tft.fillSmoothRoundRect(r.x, r.y, r.w, r.h, r.r, pal.card, pal.canvas);

  bool anyValid = vm.forecast[0].valid || vm.forecast[1].valid || vm.forecast[2].valid;
  if (!anyValid) {
    loadFontExclusive(kFontUiZh());
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(pal.textSecondary, pal.card);
    tft.drawString("未来三天预报 · 待接入天气源", r.x + r.w / 2, r.y + r.h / 2);
    return;
  }

  int16_t colW = r.w / 3;
  for (int i = 0; i < 3; ++i) {
    const ForecastItem& item = vm.forecast[i];
    int16_t cx = r.x + colW * i + colW / 2;
    loadFontExclusive(kFontUiZh());
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(pal.textSecondary, pal.card);
    // 18px 中文字库的斜杠向下占 10px；三行一起上移，给日期和温度各留 3px。
    tft.drawString(item.valid ? item.dayLabel : "--", cx, r.y + 13);

    drawWeatherIcon(tft, item.valid ? item.icon : WeatherIconId::Pending, cx, r.y + 30, 16, pal, pal.card);

    if (item.valid) {
      char rangeBuf[20];
      snprintf(rangeBuf, sizeof(rangeBuf), "%d/%d°",
               static_cast<int>(item.lowC),
               static_cast<int>(item.highC));
      tft.setTextColor(pal.textPrimary, pal.card);
      tft.drawString(rangeBuf, cx, r.y + 49);
    }
  }
}

}  // namespace ui

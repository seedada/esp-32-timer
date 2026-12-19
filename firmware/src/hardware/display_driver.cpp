#include "hardware/display_driver.h"
#include "hardware/board_pins.h"
#include <TJpg_Decoder.h>

namespace {
TFT_eSPI* activeScreen = nullptr;
constexpr int16_t kLeftMargin = 20;
constexpr int16_t kLiveMetricsY = 140;
constexpr int16_t kUptimeY = 278;

/**
 * 功能：将 TJpg_Decoder 解码出的 RGB565 像素块直接推送至并口屏幕。
 * 参数：x/y 起始坐标、w/h 块宽高、pixels RGB565 缓冲。
 * 用法：TJpgDec.setCallback(pushJpegBlock);
 */
bool pushJpegBlock(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* pixels) {
  if (!activeScreen || y >= activeScreen->height()) {
    return false;
  }
  activeScreen->pushImage(x, y, w, h, pixels);
  return true;
}
}  // namespace

bool DisplayDriver::begin() {
  rotation_ = CLOCK_SCREEN_ROTATION;
#if CLOCK_HARDWARE_ENABLED
  // 严格遵循原厂时序：先配置 GPIO0 1kHz/10 位非反相 PWM 背光，再执行并口屏幕初始化
  ledcSetup(CLOCK_BACKLIGHT_CHANNEL, CLOCK_BACKLIGHT_HZ, CLOCK_BACKLIGHT_BITS);
  ledcAttachPin(CLOCK_BACKLIGHT_PIN, CLOCK_BACKLIGHT_CHANNEL);
  setBrightness(CLOCK_BACKLIGHT_DEFAULT_DUTY);

  tft_.init();
  tft_.setRotation(rotation_);
  width_ = tft_.width();
  height_ = tft_.height();
  tft_.fillScreen(TFT_BLACK);

  activeScreen = &tft_;
  TJpgDec.setJpgScale(1);
  TJpgDec.setSwapBytes(true);
  TJpgDec.setCallback(pushJpegBlock);
  ready_ = true;
#else
  ready_ = false;
#endif
  return ready_;
}

void DisplayDriver::setBrightness(uint16_t duty) {
  currentDuty_ = duty > CLOCK_BACKLIGHT_MAX_DUTY ? CLOCK_BACKLIGHT_MAX_DUTY : duty;
#if CLOCK_HARDWARE_ENABLED
  ledcWrite(CLOCK_BACKLIGHT_CHANNEL, currentDuty_);
#endif
}

void DisplayDriver::renderBootStatus(const char* version,
                                     const char* networkLine,
                                     const char* sensorLine,
                                     const char* tfLine1,
                                     const char* tfLine2,
                                     const char* tfCsdLine) {
  if (!ready_) {
    return;
  }
  tft_.fillScreen(TFT_BLACK);
  tft_.setTextDatum(TL_DATUM);
  tft_.setTextColor(TFT_WHITE, TFT_BLACK);
  tft_.drawString("Weather Clock v2", kLeftMargin, 16, 4);

  tft_.setTextColor(0x9CF3, TFT_BLACK);
  tft_.drawString(String("Firmware: ") + version, kLeftMargin, 54, 2);
  tft_.drawString(String("Display : ILI9486 ") + width_ + "x" + height_, kLeftMargin, 78, 2);
  tft_.drawString(String("Sensor  : ") + sensorLine, kLeftMargin, 104, 2);

  tft_.setTextColor(0xBDF7, TFT_BLACK);
  tft_.drawString(String("TF Card : ") + tfLine1, kLeftMargin, 166, 2);
  tft_.drawString(String("TF Diag : ") + tfLine2, kLeftMargin, 188, 2);
  tft_.drawString(String("TF CSD  : ") + tfCsdLine, kLeftMargin, 210, 2);

  tft_.setTextColor(0x7BEF, TFT_BLACK);
  tft_.drawString(String("WiFi AP : ") + networkLine, kLeftMargin, 236, 2);
  tft_.drawString("Web UI  : http://192.168.4.1", kLeftMargin, 257, 2);
}

void DisplayDriver::updateLiveMetrics(const char* readingLine, uint32_t uptimeSeconds) {
  if (!ready_) {
    return;
  }
  tft_.setTextDatum(TL_DATUM);
  // 用背景填充替代整屏重绘，避免每秒/每次采样造成肉眼可见闪烁
  tft_.fillRect(kLeftMargin, kLiveMetricsY, width_ - kLeftMargin * 2, 22, TFT_BLACK);
  tft_.setTextColor(0xFFE0, TFT_BLACK);
  tft_.drawString(String("Reading : ") + readingLine, kLeftMargin, kLiveMetricsY, 2);

  tft_.fillRect(kLeftMargin, kUptimeY, width_ - kLeftMargin * 2, 22, TFT_BLACK);
  tft_.setTextColor(0x7E0, TFT_BLACK);
  tft_.drawString(String("Status  : Running  Uptime ") + uptimeSeconds + "s", kLeftMargin, kUptimeY, 2);
}

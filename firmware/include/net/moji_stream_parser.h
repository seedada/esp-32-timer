#pragma once
#include <stddef.h>
#include <stdint.h>
#include "net/weather_types.h"

namespace net {

/**
 * 功能：墨迹天气网页流式滑窗解析器（总内存 < 2 KB，彻底替代旧工程 65 KB 整页 String 缓冲）。
 * 用法：逐块调用 feed(chunk, len)，全部数据喂完后调用 finish(state, isNight)。
 */
class MojiStreamParser {
 public:
  void reset();
  void feed(const char* data, size_t len);
  bool finish(WeatherState& out, bool isNight) const;

 private:
  void handleLine(const char* text);
  void tryExtractCurrentTemp(const char* buf);
  void tryExtractHumidityWind(const char* buf);
  void tryExtractForecastBlock(const char* buf);

  static constexpr size_t kWindowCap = 1280;
  char window_[kWindowCap + 1] = {0};
  size_t windowLen_ = 0;

  bool hasTemp_ = false;
  float tempC_ = 0.0f;
  bool hasDesc_ = false;
  char desc_[24] = "";
  bool hasHumidity_ = false;
  float humidityPct_ = 0.0f;
  char wind_[24] = "";

  uint8_t forecastCount_ = 0;
  char fcDesc_[3][24] = {{0}};
  bool fcHasRange_[3] = {false, false, false};
  int16_t fcLow_[3] = {0, 0, 0};
  int16_t fcHigh_[3] = {0, 0, 0};
  bool inForecastBlock_ = false;
  bool inWeaWeather_ = false;
  bool inWeaAbout_ = false;
  bool seenTempTag_ = false;
  bool seenHumTag_ = false;
  size_t lastForecastStart_ = 0;
};

}  // namespace net

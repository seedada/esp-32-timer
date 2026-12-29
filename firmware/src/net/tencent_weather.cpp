#include "net/tencent_weather.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace net {
// 映射头还引入 Arduino String；离线样本只链接这两个不依赖硬件的函数。
ui::WeatherIconId mapChineseWeatherToIcon(const char* desc, bool isNight);
const char* relativeDayLabel(int index);

namespace {
/** 接口常用字符串表达读数，不能让缺失或带单位的字段被当成 0。
 * field 为原始字段，非法值返回 NaN；例如 number(observe["degree"])。
 */
float number(JsonVariantConst field) {
  if (field.is<float>()) return field.as<float>();
  const char* text = field.as<const char*>();
  if (!text || !*text || strspn(text, "0123456789+-.") != strlen(text)) return NAN;
  char* end = nullptr;
  const float value = strtof(text, &end);
  return end != text && !*end ? value : NAN;
}

bool validTemperature(float value) {
  return value >= -100 && value <= 100;
}

const char* weatherText(JsonVariantConst field) {
  const char* text = field | "";
  return text[strspn(text, " \t\r\n-")] ? text : "";
}
}  // namespace

void tencentFilter(JsonDocument& filter) {
  filter.clear();
  filter["status"] = true;
  JsonObject data = filter.createNestedObject("data");
  JsonObject observe = data.createNestedObject("observe");
  observe["degree"] = true;
  observe["humidity"] = true;
  observe["pressure"] = true;
  observe["weather"] = true;
  observe["wind_power"] = true;
  JsonObject day = data.createNestedObject("forecast_24h").createNestedObject("*");
  day["time"] = true;
  day["min_degree"] = true;
  day["max_degree"] = true;
  day["day_weather"] = true;
  day["night_weather"] = true;
}

bool parseTencent(const JsonDocument& doc, time_t epoch, WeatherState& out) {
  out.valid = false;
  snprintf(out.lastError, sizeof(out.lastError), "腾讯天气数据无效，请检查地区或稍后重试");
  if (doc.overflowed() || doc["status"] != 200) return false;
  const JsonObjectConst observe = doc["data"]["observe"];
  const float temp = number(observe["degree"]);
  const char* description = weatherText(observe["weather"]);
  if (!validTemperature(temp) || !*description || strlen(description) >= sizeof(out.description)) return false;

  // 固定东八区后按 UTC 拆日，不依赖主机时区，也不手算月末和跨年进位。
  const JsonObjectConst days = doc["data"]["forecast_24h"];
  bool hasForecast = false;
  bool night = false;
  for (int i = 0; i < 3; ++i) {
    WeatherForecastDay& target = out.forecast[i];
    target = WeatherForecastDay{};
    const time_t beijing = epoch + 8 * 3600 + i * 86400;
    struct tm local;
    char date[11];
    if (!gmtime_r(&beijing, &local) || !strftime(date, sizeof(date), "%Y-%m-%d", &local)) return false;
    if (i == 0) night = local.tm_hour >= 19 || local.tm_hour < 7;
    for (JsonPairConst entry : days) {
      const JsonVariantConst day = entry.value();
      if (strcmp(day["time"] | "", date)) continue;
      const float low = number(day["min_degree"]);
      const float high = number(day["max_degree"]);
      if (!validTemperature(low) || !validTemperature(high) || low > high) continue;
      const char* weather = weatherText(day["day_weather"]);
      if (!*weather) weather = weatherText(day["night_weather"]);
      if (!*weather) continue;
      target.valid = true;
      snprintf(target.dayLabel, sizeof(target.dayLabel), "%s", relativeDayLabel(i));
      target.lowC = static_cast<int16_t>(roundf(low));
      target.highC = static_cast<int16_t>(roundf(high));
      target.icon = mapChineseWeatherToIcon(weather, false);
      hasForecast = true;
      break;
    }
  }
  if (!hasForecast) return false;

  out.tempC = temp;
  out.icon = mapChineseWeatherToIcon(description, night);
  snprintf(out.description, sizeof(out.description), "%s", description);
  const float humidity = number(observe["humidity"]);
  out.hasHumidity = humidity >= 0 && humidity <= 100;
  out.humidityPct = out.hasHumidity ? humidity : 0;
  const float pressure = number(observe["pressure"]);
  out.hasPressure = isfinite(pressure) && pressure > 0;
  out.pressureKpa = out.hasPressure ? pressure / 10.0f : 0;
  const char* wind = observe["wind_power"] | "";
  out.windText[0] = '\0';
  if (*wind && strlen(wind) + sizeof("级") <= sizeof(out.windText)) {
    snprintf(out.windText, sizeof(out.windText), "%s级", wind);
  }
  out.valid = true;
  out.lastError[0] = '\0';
  return true;
}

}  // namespace net

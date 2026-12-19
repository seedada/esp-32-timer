#include "net/moji_stream_parser.h"
#include "net/weather_mappers.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace net {

namespace {
bool extractBetween(const char* src, const char* startTag, const char* endTag, char* out, size_t outLen) {
  const char* a = strstr(src, startTag);
  if (!a) return false;
  a += strlen(startTag);
  const char* b = strstr(a, endTag);
  if (!b) return false;
  size_t n = 0;
  bool inTag = false;
  for (const char* p = a; p < b && n + 1 < outLen; ++p) {
    if (*p == '<') { inTag = true; continue; }
    if (*p == '>') { inTag = false; continue; }
    if (inTag) continue;
    unsigned char ch = static_cast<unsigned char>(*p);
    if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
      if (n > 0 && out[n - 1] != ' ') out[n++] = ' ';
      continue;
    }
    out[n++] = *p;
  }
  while (n > 0 && out[n - 1] == ' ') --n;
  out[n] = '\0';
  return n > 0;
}

bool parseFirstFloat(const char* s, float minV, float maxV, float& out) {
  if (!s) return false;
  while (*s && !(isdigit(static_cast<unsigned char>(*s)) || *s == '-')) ++s;
  if (!*s) return false;
  char* endPtr = nullptr;
  float v = strtof(s, &endPtr);
  if (endPtr == s || v < minV || v > maxV) return false;
  out = v;
  return true;
}

bool parseTempPair(const char* s, int16_t& lowOut, int16_t& highOut) {
  if (!s) return false;
  const char* p = s;
  float vals[2] = {0.0f, 0.0f};
  int found = 0;
  while (*p && found < 2) {
    if (isdigit(static_cast<unsigned char>(*p)) ||
        (*p == '-' && isdigit(static_cast<unsigned char>(p[1])))) {
      char* endPtr = nullptr;
      float v = strtof(p, &endPtr);
      if (endPtr != p && v >= -60.0f && v <= 60.0f) {
        vals[found++] = v;
        p = endPtr;
        continue;
      }
    }
    ++p;
  }
  if (found < 2) return false;
  int16_t a = static_cast<int16_t>(vals[0] >= 0 ? vals[0] + 0.5f : vals[0] - 0.5f);
  int16_t b = static_cast<int16_t>(vals[1] >= 0 ? vals[1] + 0.5f : vals[1] - 0.5f);
  lowOut = a < b ? a : b;
  highOut = a < b ? b : a;
  return true;
}
}  // namespace

void MojiStreamParser::reset() {
  memset(this, 0, sizeof(*this));
}

void MojiStreamParser::tryExtractCurrentTemp(const char* buf) {
  if (!hasTemp_) {
    char tmp[32];
    if (extractBetween(buf, "<em>", "</em>", tmp, sizeof(tmp))) {
      float v = 0.0f;
      if (parseFirstFloat(tmp, -60.0f, 65.0f, v)) {
        tempC_ = v;
        hasTemp_ = true;
      }
    }
  }
  if (!hasDesc_) {
    char tmp[32];
    if (extractBetween(buf, "<b>", "</b>", tmp, sizeof(tmp))) {
      strlcpy(desc_, tmp, sizeof(desc_));
      hasDesc_ = true;
    }
  }
  if (hasTemp_ && hasDesc_) {
    inWeaWeather_ = false;
  }
}

void MojiStreamParser::tryExtractHumidityWind(const char* buf) {
  if (!hasHumidity_) {
    char tmp[48];
    if (extractBetween(buf, "<span>", "</span>", tmp, sizeof(tmp))) {
      if (strchr(tmp, '%') != nullptr) {
        float v = 0.0f;
        if (parseFirstFloat(tmp, 0.0f, 100.0f, v)) {
          humidityPct_ = v;
          hasHumidity_ = true;
        }
      }
    }
  }
  if (wind_[0] == '\0') {
    char tmp[48];
    if (extractBetween(buf, "<em>", "</em>", tmp, sizeof(tmp))) {
      if (strlen(tmp) > 0 && strlen(tmp) < sizeof(wind_)) {
        strlcpy(wind_, tmp, sizeof(wind_));
      }
    }
  }
  if (hasHumidity_ && wind_[0] != '\0') {
    inWeaAbout_ = false;
  }
}

void MojiStreamParser::tryExtractForecastBlock(const char* buf) {
  if (forecastCount_ >= 3) {
    inForecastBlock_ = false;
    return;
  }
  const char* endUl = strstr(buf, "</ul>");
  if (!endUl) {
    return;
  }
  uint8_t idx = forecastCount_;
  // 从 <li> 中尽量提取天气关键词与形如 "8° / 19°" 的温度区间
  const char* altPos = strstr(buf, "alt=\"");
  if (altPos && altPos < endUl) {
    char altTxt[24];
    if (extractBetween(altPos, "alt=\"", "\"", altTxt, sizeof(altTxt))) {
      strlcpy(fcDesc_[idx], altTxt, sizeof(fcDesc_[idx]));
    }
  }
  const char* degPos = strstr(buf, "°");
  if (degPos && degPos < endUl) {
    int16_t lo = 0, hi = 0;
    const char* scanStart = (degPos - buf > 20) ? (degPos - 20) : buf;
    if (parseTempPair(scanStart, lo, hi)) {
      fcLow_[idx] = lo;
      fcHigh_[idx] = hi;
      fcHasRange_[idx] = true;
    }
  }
  ++forecastCount_;
  inForecastBlock_ = false;
}

void MojiStreamParser::handleLine(const char* buf) {
  if (!hasTemp_ || !hasDesc_) {
    const char* cur = strstr(buf, "wea_weather");
    if (cur) inWeaWeather_ = true;
    if (inWeaWeather_) tryExtractCurrentTemp(cur ? cur : buf);
  }

  if (!hasHumidity_ || wind_[0] == '\0') {
    const char* about = strstr(buf, "wea_about");
    if (about) inWeaAbout_ = true;
    if (inWeaAbout_) tryExtractHumidityWind(about ? about : buf);
  }

  // 逐个消费并移除已经匹配完毕的 "days clearfix ... </ul>" 区块，避免下一帧重复计入首日
  while (forecastCount_ < 3) {
    const char* start = inForecastBlock_ ? window_ : strstr(window_, "days clearfix");
    if (!start) break;
    inForecastBlock_ = true;
    const char* endUl = strstr(start, "</ul>");
    if (!endUl) break;
    tryExtractForecastBlock(start);
    size_t drop = static_cast<size_t>((endUl + 5) - window_);
    if (drop >= windowLen_) {
      windowLen_ = 0;
      window_[0] = '\0';
      break;
    }
    memmove(window_, window_ + drop, windowLen_ - drop);
    windowLen_ -= drop;
    window_[windowLen_] = '\0';
  }
}

void MojiStreamParser::feed(const char* data, size_t len) {
  if (!data || len == 0) return;
  size_t pos = 0;
  while (pos < len) {
    size_t space = kWindowCap - windowLen_;
    size_t take = (len - pos) < space ? (len - pos) : space;
    memcpy(window_ + windowLen_, data + pos, take);
    windowLen_ += take;
    window_[windowLen_] = '\0';
    pos += take;

    handleLine(window_);

    // 保留尾部 320 字节重叠，避免标签或温度数值刚好被网络分块截断
    if (windowLen_ >= kWindowCap) {
      constexpr size_t kKeep = 320;
      memmove(window_, window_ + (windowLen_ - kKeep), kKeep);
      windowLen_ = kKeep;
      window_[windowLen_] = '\0';
    }
  }
}

bool MojiStreamParser::finish(WeatherState& out, bool isNight) const {
  if (!hasTemp_ || !hasDesc_) {
    strlcpy(out.lastError, "墨迹页面结构变化或缺少实况天气", sizeof(out.lastError));
    return false;
  }
  out.tempC = tempC_;
  out.hasHumidity = hasHumidity_;
  out.humidityPct = humidityPct_;
  strlcpy(out.description, desc_, sizeof(out.description));
  out.icon = mapChineseWeatherToIcon(desc_, isNight);
  strlcpy(out.windText, wind_, sizeof(out.windText));
  for (int i = 0; i < 3; ++i) {
    out.forecast[i].valid = fcHasRange_[i];
    strlcpy(out.forecast[i].dayLabel, relativeDayLabel(i), sizeof(out.forecast[i].dayLabel));
    out.forecast[i].icon = mapChineseWeatherToIcon(fcDesc_[i], false);
    out.forecast[i].lowC = fcLow_[i];
    out.forecast[i].highC = fcHigh_[i];
  }
  out.valid = true;
  out.lastError[0] = '\0';
  return true;
}

}  // namespace net

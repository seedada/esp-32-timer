#include "net/weather_mappers.h"
#include <mbedtls/x509_crt.h>
#include <stdio.h>
#include <string.h>

namespace net {

const char* weatherProviderToString(WeatherProvider provider) {
  switch (provider) {
    case WeatherProvider::Amap:
      return "amap";
    case WeatherProvider::Tencent:
      return "tencent";
    case WeatherProvider::OpenMeteo:
    default:
      return "openmeteo";
  }
}

bool parseWeatherProvider(const char* text, WeatherProvider& out) {
  if (!text) return false;
  if (strcmp(text, "openmeteo") == 0) {
    out = WeatherProvider::OpenMeteo;
    return true;
  }
  if (strcmp(text, "amap") == 0) {
    out = WeatherProvider::Amap;
    return true;
  }
  if (strcmp(text, "tencent") == 0) {
    out = WeatherProvider::Tencent;
    return true;
  }
  return false;
}

ui::WeatherIconId mapWmoToIcon(int code, bool isNight) {
  if (code == 0) return isNight ? ui::WeatherIconId::ClearNight : ui::WeatherIconId::Sunny;
  if (code == 1 || code == 2) {
    return isNight ? ui::WeatherIconId::Cloudy : ui::WeatherIconId::PartlyCloudy;
  }
  if (code == 3) return ui::WeatherIconId::Overcast;
  if (code == 45 || code == 48) return ui::WeatherIconId::Fog;
  if ((code >= 51 && code <= 57) || code == 61 || code == 80) return ui::WeatherIconId::RainLight;
  if ((code >= 63 && code <= 67) || code == 81 || code == 82) return ui::WeatherIconId::RainHeavy;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return ui::WeatherIconId::Snow;
  if (code >= 95) return ui::WeatherIconId::Thunderstorm;
  return ui::WeatherIconId::Cloudy;
}

const char* mapWmoToText(int code) {
  if (code == 0) return "晴";
  if (code == 1 || code == 2) return "多云";
  if (code == 3) return "阴";
  if (code == 45 || code == 48) return "雾";
  if (code >= 51 && code <= 57) return "小雨";
  if (code == 61 || code == 80) return "阵雨";
  if (code == 63) return "中雨";
  if (code >= 65 && code <= 67) return "大雨";
  if (code == 81 || code == 82) return "暴雨";
  if (code >= 71 && code <= 77) return "小雪";
  if (code == 85 || code == 86) return "阵雪";
  if (code >= 95) return "雷阵雨";
  return "多云";
}

ui::WeatherIconId mapChineseWeatherToIcon(const char* desc, bool isNight) {
  if (!desc || !desc[0]) return ui::WeatherIconId::Pending;
  if (strstr(desc, "雷")) return ui::WeatherIconId::Thunderstorm;
  if (strstr(desc, "暴") && strstr(desc, "雨")) return ui::WeatherIconId::RainHeavy;
  if (strstr(desc, "大雨") || strstr(desc, "中雨")) return ui::WeatherIconId::RainHeavy;
  if (strstr(desc, "雨")) return ui::WeatherIconId::RainLight;
  if (strstr(desc, "雪") || strstr(desc, "冰雹")) return ui::WeatherIconId::Snow;
  if (strstr(desc, "雾") || strstr(desc, "霾") || strstr(desc, "沙") || strstr(desc, "尘")) {
    return ui::WeatherIconId::Fog;
  }
  if (strstr(desc, "风")) return ui::WeatherIconId::Windy;
  if (strstr(desc, "阴")) return ui::WeatherIconId::Overcast;
  if (strstr(desc, "多云") && strstr(desc, "晴")) {
    return isNight ? ui::WeatherIconId::Cloudy : ui::WeatherIconId::PartlyCloudy;
  }
  if (strstr(desc, "多云")) return ui::WeatherIconId::Cloudy;
  if (strstr(desc, "晴")) return isNight ? ui::WeatherIconId::ClearNight : ui::WeatherIconId::Sunny;
  return ui::WeatherIconId::Cloudy;
}

void formatWindScaleFromKmh(float kmh, char* buf, size_t len) {
  int level = 0;
  if (kmh < 1.0f) level = 0;
  else if (kmh < 6.0f) level = 1;
  else if (kmh < 12.0f) level = 2;
  else if (kmh < 20.0f) level = 3;
  else if (kmh < 29.0f) level = 4;
  else if (kmh < 39.0f) level = 5;
  else if (kmh < 50.0f) level = 6;
  else if (kmh < 62.0f) level = 7;
  else level = 8;

  if (level <= 1) {
    snprintf(buf, len, "微风");
  } else {
    snprintf(buf, len, "%d级风", level);
  }
}

const char* relativeDayLabel(int index) {
  switch (index) {
    case 0: return "今天";
    case 1: return "明天";
    case 2: return "后天";
    default: return "--";
  }
}

bool validateCustomRootCaPem(const String& pem, bool checkTime, String& errorOut) {
  if (pem.length() == 0 || pem.length() > 3800U) {
    errorOut = "根证书长度须为 1–3800 字节（适配 NVS 单条上限）";
    return false;
  }
  if (pem.indexOf("PRIVATE KEY") >= 0) {
    errorOut = "拒绝私钥，请仅上传公开根 CA 证书";
    return false;
  }
  if (pem.indexOf("BEGIN CERTIFICATE") < 0) {
    errorOut = "未检测到 PEM 证书头";
    return false;
  }
  mbedtls_x509_crt chain;
  mbedtls_x509_crt_init(&chain);
  int ret = mbedtls_x509_crt_parse(&chain,
                                   reinterpret_cast<const unsigned char*>(pem.c_str()),
                                   pem.length() + 1);
  bool usable = false;
  if (ret == 0) {
    for (const mbedtls_x509_crt* crt = &chain; crt && crt->raw.p; crt = crt->next) {
      if (!crt->ca_istrue) continue;
      if (!checkTime ||
          (!mbedtls_x509_time_is_past(&crt->valid_to) &&
           !mbedtls_x509_time_is_future(&crt->valid_from))) {
        usable = true;
      }
    }
  }
  mbedtls_x509_crt_free(&chain);
  if (!usable) {
    errorOut = "证书格式错误、不是 CA 根证书或已过期";
    return false;
  }
  return true;
}

}  // namespace net

namespace ui {
const char* weatherIconToString(WeatherIconId icon) {
  switch (icon) {
    case WeatherIconId::Sunny: return "sunny";
    case WeatherIconId::ClearNight: return "clear_night";
    case WeatherIconId::PartlyCloudy: return "partly_cloudy";
    case WeatherIconId::Cloudy: return "cloudy";
    case WeatherIconId::Overcast: return "overcast";
    case WeatherIconId::RainLight: return "rain_light";
    case WeatherIconId::RainHeavy: return "rain_heavy";
    case WeatherIconId::Thunderstorm: return "thunderstorm";
    case WeatherIconId::Snow: return "snow";
    case WeatherIconId::Fog: return "fog";
    case WeatherIconId::Windy: return "windy";
    case WeatherIconId::Pending:
    default: return "pending";
  }
}
}  // namespace ui

#pragma once
#include <Arduino.h>
#include "net/weather_types.h"

namespace net {

/** 功能：将 Open-Meteo WMO 天气码映射为中文描述与双端统一图标枚举。 */
ui::WeatherIconId mapWmoToIcon(int code, bool isNight);
const char* mapWmoToText(int code);

/** 功能：将高德/腾讯中文天气描述映射为统一图标枚举。 */
ui::WeatherIconId mapChineseWeatherToIcon(const char* desc, bool isNight);

/** 功能：把风速（km/h）换算为简短风力级别文本（例如 "2级"），适配 164px 天气卡。 */
void formatWindScaleFromKmh(float kmh, char* buf, size_t len);

/** 功能：提取简单日期/索引对应的“今天/明天/后天”标签。 */
const char* relativeDayLabel(int index);

/**
 * 功能：校验用户上传的自定义根 CA PEM（拒绝私钥、非 CA、超长及已过期证书）。
 * 参数：pem 公钥文本；checkTime 是否校验当前有效期；errorOut 失败原因。
 */
bool validateCustomRootCaPem(const String& pem, bool checkTime, String& errorOut);

}  // namespace net

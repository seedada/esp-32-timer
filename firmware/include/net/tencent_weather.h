#pragma once
#include <time.h>
#include <ArduinoJson.h>
#include "net/weather_types.h"

namespace net {

/** 图片地址不参与显示，反序列化前就排除，避免耗尽文档空间。
 * filter 为过滤条件；示例：StaticJsonDocument<512> filter; tencentFilter(filter);
 */
void tencentFilter(JsonDocument& filter);

/** 腾讯预报含昨天，须按北京时间而非序号选日。
 * doc 必须是成功反序列化的响应，epoch 为 UTC 秒，out 为本次快照，失败原因见 lastError。
 * 示例：if (parseTencent(doc, time(nullptr), out)) publish(out);
 */
bool parseTencent(const JsonDocument& doc, time_t epoch, WeatherState& out);

}  // namespace net

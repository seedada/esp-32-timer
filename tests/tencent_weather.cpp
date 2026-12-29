#include <cassert>
#include <cmath>
#include <cstring>
#include "net/tencent_weather.h"

namespace {
// UTC 仍为 28 日，用这个时刻能发现按 UTC 或按预报序号取今天的错误。
constexpr time_t kDec29 = 1798473600;
constexpr char kSample[] = R"({"status":200,"data":{
  "observe":{"degree":"11","humidity":"49","pressure":"964","weather":"多云","wind_power":"3-4","weather_pic":"unused"},
  "forecast_24h":{
    "0":{"time":"2026-12-28","min_degree":"4","max_degree":"10","day_weather":"阴"},
    "1":{"time":"2026-12-29","min_degree":"4","max_degree":"12","day_weather":"晴","night_weather":"雨","day_weather_pic":"unused"}
  }}})";

/** 让每份原始样本都经过实际过滤器，避免直接构造文档掩盖漏字段。
 * json 为完整响应，doc 接收过滤结果；例如 load(kSample, doc)。
 */
void load(const char* json, JsonDocument& doc) {
  StaticJsonDocument<512> filter;
  net::tencentFilter(filter);
  assert(!filter.overflowed());
  const auto error = deserializeJson(doc, json, DeserializationOption::Filter(filter));
  assert(!error && !doc.overflowed());
}

void expectFailure(const JsonDocument& doc) {
  net::WeatherState out;
  assert(!net::parseTencent(doc, kDec29, out));
  assert(!out.valid && out.lastError[0]);
}
}  // namespace

/** 无需联网或 Arduino 运行时；示例：链接解析器和项目天气映射函数后执行测试程序。 */
int main() {
  StaticJsonDocument<3072> doc;
  net::WeatherState out;
  load(kSample, doc);
  assert(doc["data"]["observe"]["weather_pic"].isNull());
  assert(doc["data"]["forecast_24h"]["1"]["day_weather_pic"].isNull());
  assert(net::parseTencent(doc, kDec29, out));
  assert(out.valid && !out.lastError[0] && out.tempC == 11);
  assert(out.hasHumidity && out.humidityPct == 49);
  assert(out.hasPressure && std::fabs(out.pressureKpa - 96.4f) < 0.001f);
  assert(!std::strcmp(out.description, "多云") && out.icon == ui::WeatherIconId::Cloudy);
  assert(!std::strcmp(out.windText, "3-4级"));
  assert(out.forecast[0].valid && !std::strcmp(out.forecast[0].dayLabel, "今天"));
  assert(out.forecast[0].lowC == 4 && out.forecast[0].highC == 12);
  assert(out.forecast[0].icon == ui::WeatherIconId::Sunny);
  assert(!out.forecast[1].valid && !out.forecast[2].valid);

  load(R"({"status":200,"data":{"observe":{"degree":"0","weather":"晴"},"forecast_24h":{
    "3":{"time":"2027-01-02","min_degree":"-8","max_degree":"-1","night_weather":"雪"},
    "7":{"time":"2026-12-31","min_degree":"-2","max_degree":"0","day_weather":"阴"},
    "0":{"time":"2027-01-01","min_degree":"5","max_degree":"1","day_weather":"晴"}
  }}})", doc);
  const time_t dec31 = kDec29 + 2 * 86400;
  assert(net::parseTencent(doc, dec31, out));
  assert(out.tempC == 0 && out.icon == ui::WeatherIconId::ClearNight);
  assert(!out.hasHumidity && !out.hasPressure && !out.windText[0]);
  assert(out.forecast[0].valid && out.forecast[0].lowC == -2 && out.forecast[0].highC == 0);
  assert(!out.forecast[1].valid && out.forecast[2].valid);
  assert(!std::strcmp(out.forecast[2].dayLabel, "后天") && out.forecast[2].icon == ui::WeatherIconId::Snow);
  doc["data"]["forecast_24h"]["0"]["min_degree"] = "-5";
  doc["data"]["forecast_24h"]["7"]["max_degree"] = "0x";
  assert(net::parseTencent(doc, dec31, out));
  assert(!out.forecast[0].valid && out.forecast[1].valid && !std::strcmp(out.forecast[1].dayLabel, "明天"));

  load(kSample, doc);
  JsonObject observe = doc["data"]["observe"];
  observe["humidity"] = "101";
  observe["pressure"] = "0";
  assert(net::parseTencent(doc, kDec29, out) && !out.hasHumidity && !out.hasPressure);
  const char* invalid[] = {"", " ", "12C", "NaN", "inf", "-101", "100.1", nullptr};
  for (const char* text : invalid) {
    observe["degree"] = text;
    expectFailure(doc);
  }
  observe["degree"] = "-1";
  observe["weather"] = "";
  expectFailure(doc);
  observe["weather"] = "晴";
  doc["status"] = 500;
  expectFailure(doc);
  doc["status"] = 200;
  doc["data"]["forecast_24h"]["1"].remove("min_degree");
  assert(!net::parseTencent(doc, kDec29, out));
  assert(std::strstr(out.lastError, "请检查地区或稍后重试"));
  load(kSample, doc);
  doc["data"].remove("observe");
  expectFailure(doc);

  // 截断时文档可能已含所有核心字段，调用端必须先检查反序列化结果。
  StaticJsonDocument<512> filter;
  net::tencentFilter(filter);
  assert(deserializeJson(doc, kSample, sizeof(kSample) - 2, DeserializationOption::Filter(filter)) ==
         DeserializationError::IncompleteInput);
  return 0;
}

#pragma once
#include <stdint.h>
#include "ui/ui_types.h"

namespace net {

/** 功能：支持的三种天气数据源（默认 Open-Meteo 免注册免 Key）。 */
enum class WeatherProvider : uint8_t {
  OpenMeteo = 0,
  Amap = 1,
  Tencent = 3,
};

/** NVS 的 2 是旧来源，只迁移选择，不猜测地区。例如 storedProvider(2) 等待填写省市。 */
constexpr WeatherProvider storedProvider(uint8_t id) {
  return id == 1 ? WeatherProvider::Amap :
         (id == 2 || id == 3) ? WeatherProvider::Tencent : WeatherProvider::OpenMeteo;
}

/** 对地名的每个 UTF-8 字节编码，位置 0..2 对应百分号和两个十六进制位，例如 0xE5 → %E5。 */
constexpr char queryByte(uint8_t byte, unsigned position) {
  return !position ? '%' : "0123456789ABCDEF"[position == 1 ? byte >> 4 : byte & 15];
}

/** 功能：持久化于独立 NVS 命名空间 clock_v2_wx 的天气配置。 */
struct WeatherConfig {
  WeatherProvider provider = WeatherProvider::OpenMeteo;
  char cityName[32] = "北京";
  double latitude = 39.9042;
  double longitude = 116.4074;
  char amapKey[65] = "";
  char tencentProvince[64] = "";
  char tencentCity[64] = "";
  char tencentCounty[64] = "";

  // 旧地址不能推导出省市，例如升级后等待首次保存，而非请求默认坐标。
  bool needsRegion() const {
    return provider == WeatherProvider::Tencent && (!tencentProvince[0] || !tencentCity[0]);
  }
};

/** 功能：天气服务返回的未来单日预报。 */
struct WeatherForecastDay {
  bool valid = false;
  char dayLabel[8] = "";
  ui::WeatherIconId icon = ui::WeatherIconId::Pending;
  int16_t lowC = 0;
  int16_t highC = 0;
};

/** 功能：线程安全快照，供 ClockRenderer 与 HTTP 状态接口只读读取。 */
struct WeatherState {
  bool valid = false;
  bool loading = false;
  WeatherProvider provider = WeatherProvider::OpenMeteo;
  char cityName[32] = "";
  ui::WeatherIconId icon = ui::WeatherIconId::Pending;
  float tempC = 0.0f;
  bool hasHumidity = false;
  float humidityPct = 0.0f;
  bool hasPressure = false;
  float pressureKpa = 0.0f;
  char description[24] = "待接入天气源";
  char windText[24] = "";
  WeatherForecastDay forecast[3];
  int64_t updatedEpoch = 0;
  char lastError[96] = "";
  int tlsErrorCode = 0;
  bool usedCustomCa = false;
};

/**
 * 首次联网允许先显示实况；已有预报时，不能让缺日的响应抹去原有内容。
 * current 是屏幕快照，next 是本次解析结果，ok 包含网络和解析状态。
 * 用法：if (canPublishWeather(current, next, ok)) current = next;
 */
constexpr bool canPublishWeather(const WeatherState& current, const WeatherState& next, bool ok) {
  return ok && next.valid && (!current.valid || (
         (!current.forecast[0].valid || next.forecast[0].valid) &&
         (!current.forecast[1].valid || next.forecast[1].valid) &&
         (!current.forecast[2].valid || next.forecast[2].valid)));
}

const char* weatherProviderToString(WeatherProvider provider);
bool parseWeatherProvider(const char* text, WeatherProvider& out);

}  // namespace net

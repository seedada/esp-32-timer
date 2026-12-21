#include "net/weather_service.h"
#include "net/moji_stream_parser.h"
#include "net/weather_mappers.h"
#include "net/weather_root_cas_generated.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFiClientSecure.h>
#include <time.h>

namespace net {

namespace {
constexpr const char* kWxNvsNamespace = "clock_v2_wx";
constexpr uint32_t kRefreshOkIntervalMs = 15UL * 60UL * 1000UL;
constexpr uint32_t kRefreshFailIntervalMs = 30UL * 1000UL;
constexpr uint32_t kRefreshHeapRetryMs = 10UL * 1000UL;
// mbedTLS 握手分多块分配缓冲，校验“总空闲 + 最大连续块”比单独卡 55KB 连续块更准确
constexpr uint32_t kMinFreeHeapForTls = 60000UL;
constexpr uint32_t kMinMaxAllocForTls = 36000UL;
constexpr time_t kValidEpochThreshold = 1704067200L;

/** 高德温度是数字字符串，缺失或非数字不能按 0℃ 显示。
 * text 为接口原文，value 仅在有效时写入，例如 parseAmapTemp("-2", out.tempC)。
 */
bool parseAmapTemp(const char* text, float& value) {
  if (!text || !*text) return false;
  char* end = nullptr;
  const float parsed = strtof(text, &end);
  if (end == text || *end || !isfinite(parsed) || parsed < -100 || parsed > 100) return false;
  value = parsed;
  return true;
}

bool currentIsNight() {
  time_t now = time(nullptr);
  if (now < kValidEpochThreshold) return false;
  struct tm info;
  localtime_r(&now, &info);
  return info.tm_hour >= 19 || info.tm_hour < 7;
}

bool httpsGetJsonFiltered(const String& url,
                          const char* caPem,
                          const JsonDocument& filter,
                          DynamicJsonDocument& doc,
                          int& tlsCodeOut,
                          String& errorOut,
                          uint32_t timeoutMs = 12000UL) {
  WiFiClientSecure client;
  client.setCACert(caPem);
  client.setHandshakeTimeout(10);
  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(static_cast<uint16_t>(timeoutMs));
  http.useHTTP10(true);
  tlsCodeOut = 0;

  if (!http.begin(client, url)) {
    errorOut = "HTTPS 初始化失败";
    return false;
  }
  int code = http.GET();
  if (code != 200) {
    char detail[96] = {0};
    int tls = client.lastError(detail, sizeof(detail));
    tlsCodeOut = tls;
    if (code < 0 && tls != 0) {
      errorOut = String("TLS 证书校验失败(") + tls + ")";
    } else {
      errorOut = String("天气接口请求失败(") + code + ")";
    }
    http.end();
    return false;
  }
  DeserializationError err =
      deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err) {
    errorOut = String("天气 JSON 解析失败:") + err.c_str();
    return false;
  }
  return true;
}
}  // namespace

void WeatherService::begin(NetworkManager& network) {
  network_ = &network;
  lock_ = xSemaphoreCreateMutex();
  loadConfig();
  loadCustomCa();
  if (lock_) {
    state_.provider = config_.provider;
    strlcpy(state_.cityName, config_.cityName, sizeof(state_.cityName));
  }
  xTaskCreate(workerEntry, "weather", 10240, this, 1, &task_);
}

void WeatherService::loadConfig() {
  Preferences prefs;
  if (!prefs.begin(kWxNvsNamespace, true)) return;
  uint8_t p = prefs.getUChar("provider", static_cast<uint8_t>(WeatherProvider::OpenMeteo));
  if (p <= static_cast<uint8_t>(WeatherProvider::Moji)) {
    config_.provider = static_cast<WeatherProvider>(p);
  }
  String city = prefs.getString("city", config_.cityName);
  strlcpy(config_.cityName, city.c_str(), sizeof(config_.cityName));
  config_.latitude = prefs.getDouble("lat", config_.latitude);
  config_.longitude = prefs.getDouble("lon", config_.longitude);
  String key = prefs.getString("amap_key", "");
  strlcpy(config_.amapKey, key.c_str(), sizeof(config_.amapKey));
  String moji = prefs.getString("moji_url", "");
  strlcpy(config_.mojiUrl, moji.c_str(), sizeof(config_.mojiUrl));
  prefs.end();
}

void WeatherService::loadCustomCa() {
  Preferences prefs;
  if (!prefs.begin(kWxNvsNamespace, true)) return;
  customCaPem_ = prefs.getString("custom_ca", "");
  prefs.end();
}

WeatherConfig WeatherService::config() const {
  WeatherConfig copy;
  readConfig(copy);
  return copy;
}

bool WeatherService::readConfig(WeatherConfig& out) const {
  if (!lock_ || xSemaphoreTake(lock_, pdMS_TO_TICKS(50)) != pdTRUE) return false;
  out = config_;
  xSemaphoreGive(lock_);
  return true;
}

WeatherState WeatherService::state() const {
  WeatherState copy;
  // 互斥区只复制内存，不做网络或 Flash 操作。不能把锁竞争误报成天气失效。
  if (lock_ && xSemaphoreTake(lock_, portMAX_DELAY) == pdTRUE) {
    copy = state_;
    xSemaphoreGive(lock_);
  }
  return copy;
}

bool WeatherService::hasCustomCa() const {
  bool present = false;
  if (lock_ && xSemaphoreTake(lock_, pdMS_TO_TICKS(50)) == pdTRUE) {
    present = customCaPem_.length() > 0;
    xSemaphoreGive(lock_);
  }
  return present;
}

bool WeatherService::updateConfig(const WeatherConfig& next, bool keepExistingAmapKey) {
  if (next.latitude < -90.0 || next.latitude > 90.0 || next.longitude < -180.0 || next.longitude > 180.0) {
    return false;
  }
  if (next.provider == WeatherProvider::Moji && strlen(next.mojiUrl) > 0 &&
      !WeatherConfig::isMojiPage(next.mojiUrl)) {
    return false;
  }

  WeatherConfig merged = next;
  // 内存配置未能更新时不能继续写 NVS，否则重启前后使用的地址会不一致。
  if (!lock_ || xSemaphoreTake(lock_, pdMS_TO_TICKS(100)) != pdTRUE) return false;
  {
    if (keepExistingAmapKey) {
      strlcpy(merged.amapKey, config_.amapKey, sizeof(merged.amapKey));
    }
    config_ = merged;
    ++configRevision_;
    if (!state_.valid) {
      state_.provider = merged.provider;
      strlcpy(state_.cityName, merged.cityName, sizeof(state_.cityName));
    }
    // 配置变化后失效高德行政区缓存，保证新城市立即生效
    cachedAmapAdcode_[0] = '\0';
    xSemaphoreGive(lock_);
  }

  Preferences prefs;
  if (!prefs.begin(kWxNvsNamespace, false)) return false;
  prefs.putUChar("provider", static_cast<uint8_t>(merged.provider));
  prefs.putString("city", merged.cityName);
  prefs.putDouble("lat", merged.latitude);
  prefs.putDouble("lon", merged.longitude);
  prefs.putString("amap_key", merged.amapKey);
  prefs.putString("moji_url", merged.mojiUrl);
  prefs.end();

  requestRefresh();
  return true;
}

bool WeatherService::saveCustomCa(const String& pem, String& errorOut) {
  bool checkTime = (time(nullptr) >= kValidEpochThreshold);
  if (!validateCustomRootCaPem(pem, checkTime, errorOut)) {
    return false;
  }
  Preferences prefs;
  if (!prefs.begin(kWxNvsNamespace, false)) {
    errorOut = "写入 NVS 失败";
    return false;
  }
  prefs.putString("custom_ca", pem);
  prefs.end();
  if (lock_ && xSemaphoreTake(lock_, pdMS_TO_TICKS(100)) == pdTRUE) {
    customCaPem_ = pem;
    xSemaphoreGive(lock_);
  }
  requestRefresh();
  return true;
}

void WeatherService::clearCustomCa() {
  Preferences prefs;
  if (prefs.begin(kWxNvsNamespace, false)) {
    prefs.remove("custom_ca");
    prefs.end();
  }
  if (lock_ && xSemaphoreTake(lock_, pdMS_TO_TICKS(100)) == pdTRUE) {
    customCaPem_ = "";
    xSemaphoreGive(lock_);
  }
}

void WeatherService::requestRefresh() {
  refreshRequested_ = true;
  if (task_ != nullptr) {
    // 立即唤醒后台任务，避免用户点击刷新后白等最多 1 秒
    xTaskNotifyGive(task_);
  }
}

void WeatherService::tick() {
  // 预留主循环触发入口，实际 HTTPS 请求全部在后台 worker 中执行
}

void WeatherService::workerEntry(void* arg) {
  static_cast<WeatherService*>(arg)->runWorker();
}

void WeatherService::runWorker() {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
    if (!network_ || !network_->isConnected()) continue;
    // 强制先完成 NTP 校时，杜绝 1970 年时钟导致误报证书过期
    if (time(nullptr) < kValidEpochThreshold) {
      if (lock_ && xSemaphoreTake(lock_, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (!state_.valid) strlcpy(state_.lastError, "等待 NTP 校时后再请求天气", sizeof(state_.lastError));
        xSemaphoreGive(lock_);
      }
      continue;
    }

    uint32_t now = millis();
    // 有上一次有效天气不代表最近一次请求成功，失败后仍需按短周期重试。
    const auto previous = state();
    uint32_t interval = previous.valid && !previous.lastError[0] ? kRefreshOkIntervalMs : kRefreshFailIntervalMs;
    if (!refreshRequested_ && lastAttemptMs_ != 0 && (now - lastAttemptMs_) < interval) {
      continue;
    }

    uint32_t freeHeap = ESP.getFreeHeap();
    uint32_t maxAlloc = ESP.getMaxAllocHeap();
    if (freeHeap < kMinFreeHeapForTls || maxAlloc < kMinMaxAllocForTls) {
      unsigned int freeKb = static_cast<unsigned int>(freeHeap / 1024UL);
      unsigned int maxKb = static_cast<unsigned int>(maxAlloc / 1024UL);
      if (lock_ && xSemaphoreTake(lock_, pdMS_TO_TICKS(50)) == pdTRUE) {
        snprintf(state_.lastError,
                 sizeof(state_.lastError),
                 "堆内存偏紧(空闲 %uKB/最大 %uKB)，稍后重试",
                 freeKb,
                 maxKb);
        xSemaphoreGive(lock_);
      }
      // 保留 refreshRequested_ 并直接等待 10 秒重试（若用户再次点刷新可立即重新检查）
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kRefreshHeapRetryMs));
      continue;
    }

    refreshRequested_ = false;
    lastAttemptMs_ = now;

    WeatherConfig cfgSnap;
    String caSnap;
    if (!lock_ || xSemaphoreTake(lock_, portMAX_DELAY) != pdTRUE) continue;
    const uint32_t revision = configRevision_;
    cfgSnap = config_;
    caSnap = customCaPem_;
    state_.loading = true;
    xSemaphoreGive(lock_);

    WeatherState next;
    next.provider = cfgSnap.provider;
    strlcpy(next.cityName, cfgSnap.cityName, sizeof(next.cityName));
    const char* customCaPtr = caSnap.length() > 0 ? caSnap.c_str() : nullptr;
    bool ok = fetchCurrentProvider(cfgSnap, customCaPtr, next);

    if (xSemaphoreTake(lock_, portMAX_DELAY) == pdTRUE) {
      if (revision != configRevision_) {
        state_.loading = false;
        refreshRequested_ = true;
      } else if (canPublishWeather(state_, next, ok)) {
        next.updatedEpoch = static_cast<int64_t>(time(nullptr));
        next.loading = false;
        state_ = next;
      } else {
        state_.loading = false;
        state_.tlsErrorCode = next.tlsErrorCode;
        state_.usedCustomCa = next.usedCustomCa;
        strlcpy(state_.lastError, next.lastError[0] ? next.lastError : "天气数据不完整，保留上次结果",
                sizeof(state_.lastError));
      }
      xSemaphoreGive(lock_);
    }
  }
}

bool WeatherService::fetchCurrentProvider(const WeatherConfig& cfg,
                                          const char* customCaPem,
                                          WeatherState& out) {
  // 直接传递 .rodata 指针，避免每次 HTTPS 请求在堆上重复拷贝 7.2KB 根证书集合
  const bool usingCustom = (customCaPem != nullptr && customCaPem[0] != '\0');
  const char* primaryCa = usingCustom ? customCaPem : kWeatherRootCasPem;
  out.usedCustomCa = usingCustom;
  auto runWithCa = [&](const char* caPtr) {
    if (cfg.provider == WeatherProvider::Amap) return fetchAmap(cfg, caPtr, out);
    if (cfg.provider == WeatherProvider::Moji) return fetchMoji(cfg, caPtr, out);
    return fetchOpenMeteo(cfg, caPtr, out);
  };

  bool ok = runWithCa(primaryCa);
  // 若用户自定义根 CA 发生 TLS 错误，自动用内置 5 张长期根证书严格复验一次
  if (!ok && out.tlsErrorCode != 0 && usingCustom) {
    out.usedCustomCa = false;
    ok = runWithCa(kWeatherRootCasPem);
  }
  return ok;
}

bool WeatherService::fetchOpenMeteo(const WeatherConfig& cfg, const char* caPem, WeatherState& out) {
  String url = String("https://api.open-meteo.com/v1/forecast?latitude=") +
               String(cfg.latitude, 4) + "&longitude=" + String(cfg.longitude, 4) +
               "&current=temperature_2m,relative_humidity_2m,surface_pressure,weather_code,wind_speed_10m"
               "&daily=weather_code,temperature_2m_max,temperature_2m_min&forecast_days=3&timezone=Asia%2FShanghai";

  StaticJsonDocument<256> filter;
  JsonObject curF = filter.createNestedObject("current");
  curF["temperature_2m"] = true;
  curF["relative_humidity_2m"] = true;
  curF["surface_pressure"] = true;
  curF["weather_code"] = true;
  curF["wind_speed_10m"] = true;
  JsonObject dailyF = filter.createNestedObject("daily");
  dailyF["weather_code"] = true;
  dailyF["temperature_2m_max"] = true;
  dailyF["temperature_2m_min"] = true;

  DynamicJsonDocument doc(2048);
  String err;
  // 海外接口实测握手耗时较高，放宽到 12 秒避免边缘网络反复半途断开
  if (!httpsGetJsonFiltered(url, caPem, filter, doc, out.tlsErrorCode, err, 12000UL)) {
    strlcpy(out.lastError, err.c_str(), sizeof(out.lastError));
    return false;
  }

  JsonObject cur = doc["current"];
  if (!cur["temperature_2m"].is<float>() || !cur["weather_code"].is<int>()) {
    strlcpy(out.lastError, "Open-Meteo 响应缺少核心字段", sizeof(out.lastError));
    return false;
  }
  bool night = currentIsNight();
  int code = cur["weather_code"].as<int>();
  out.tempC = cur["temperature_2m"].as<float>();
  out.hasHumidity = cur["relative_humidity_2m"].is<float>();
  out.humidityPct = out.hasHumidity ? cur["relative_humidity_2m"].as<float>() : 0.0f;
  out.hasPressure = cur["surface_pressure"].is<float>();
  out.pressureKpa = out.hasPressure ? cur["surface_pressure"].as<float>() / 10.0f : 0.0f;
  out.icon = mapWmoToIcon(code, night);
  strlcpy(out.description, mapWmoToText(code), sizeof(out.description));
  if (cur["wind_speed_10m"].is<float>()) {
    formatWindScaleFromKmh(cur["wind_speed_10m"].as<float>(), out.windText, sizeof(out.windText));
  }

  JsonObject daily = doc["daily"];
  for (int i = 0; i < 3; ++i) {
    if (daily["temperature_2m_min"][i].is<float>() && daily["temperature_2m_max"][i].is<float>()) {
      out.forecast[i].valid = true;
      strlcpy(out.forecast[i].dayLabel, relativeDayLabel(i), sizeof(out.forecast[i].dayLabel));
      int fc = daily["weather_code"][i] | code;
      out.forecast[i].icon = mapWmoToIcon(fc, false);
      out.forecast[i].lowC = static_cast<int16_t>(roundf(daily["temperature_2m_min"][i].as<float>()));
      out.forecast[i].highC = static_cast<int16_t>(roundf(daily["temperature_2m_max"][i].as<float>()));
    }
  }
  out.valid = true;
  out.lastError[0] = '\0';
  return true;
}

bool WeatherService::fetchAmap(const WeatherConfig& cfg, const char* caPem, WeatherState& out) {
  if (!cfg.amapKey[0]) {
    strlcpy(out.lastError, "未填写高德 Web 服务 Key", sizeof(out.lastError));
    return false;
  }
  String base = "https://restapi.amap.com/v3/";
  String adcode;
  double latDiff = 0.0;
  double lonDiff = 0.0;
  bool cacheHit = false;
  if (lock_ && xSemaphoreTake(lock_, pdMS_TO_TICKS(50)) == pdTRUE) {
    latDiff = cfg.latitude - cachedAmapLat_;
    lonDiff = cfg.longitude - cachedAmapLon_;
    cacheHit = strlen(cachedAmapAdcode_) == 6 &&
               (latDiff > -0.001 && latDiff < 0.001) &&
               (lonDiff > -0.001 && lonDiff < 0.001);
    if (cacheHit) adcode = cachedAmapAdcode_;
    xSemaphoreGive(lock_);
  }
  if (!cacheHit) {
    StaticJsonDocument<128> f;
    f["adcode"] = true;
    f["regeocode"]["addressComponent"]["adcode"] = true;
    DynamicJsonDocument doc(1024);
    String err;
    String locUrl = (cfg.latitude != 0.0 || cfg.longitude != 0.0)
                        ? (base + "geocode/regeo?extensions=base&location=" +
                           String(cfg.longitude, 4) + "," + String(cfg.latitude, 4) +
                           "&key=" + cfg.amapKey)
                        : (base + "ip?key=" + cfg.amapKey);
    if (!httpsGetJsonFiltered(locUrl, caPem, f, doc, out.tlsErrorCode, err, 8000UL)) {
      strlcpy(out.lastError, err.c_str(), sizeof(out.lastError));
      return false;
    }
    adcode = doc["adcode"] | String(doc["regeocode"]["addressComponent"]["adcode"] | "");
    if (adcode.length() == 6 && lock_ && xSemaphoreTake(lock_, pdMS_TO_TICKS(50)) == pdTRUE) {
      strlcpy(cachedAmapAdcode_, adcode.c_str(), sizeof(cachedAmapAdcode_));
      cachedAmapLat_ = cfg.latitude;
      cachedAmapLon_ = cfg.longitude;
      xSemaphoreGive(lock_);
    }
  }
  if (adcode.length() != 6) {
    strlcpy(out.lastError, "高德定位失败，请检查 Key 或坐标", sizeof(out.lastError));
    return false;
  }

  auto clearAmapCache = [this]() {
    if (lock_ && xSemaphoreTake(lock_, pdMS_TO_TICKS(50)) == pdTRUE) {
      cachedAmapAdcode_[0] = '\0';
      xSemaphoreGive(lock_);
    }
  };

  {
    StaticJsonDocument<160> f;
    f["lives"][0]["city"] = true;
    f["lives"][0]["weather"] = true;
    f["lives"][0]["temperature"] = true;
    f["lives"][0]["humidity"] = true;
    f["lives"][0]["windpower"] = true;
    DynamicJsonDocument doc(1024);
    String err;
    String url = base + "weather/weatherInfo?extensions=base&city=" + adcode + "&key=" + cfg.amapKey;
    if (!httpsGetJsonFiltered(url, caPem, f, doc, out.tlsErrorCode, err, 8000UL)) {
      clearAmapCache();
      strlcpy(out.lastError, err.c_str(), sizeof(out.lastError));
      return false;
    }
    JsonObject live = doc["lives"][0];
    if (live.isNull()) {
      clearAmapCache();
      strlcpy(out.lastError, "高德实况数据为空", sizeof(out.lastError));
      return false;
    }
    if (!parseAmapTemp(live["temperature"] | "", out.tempC) || !(live["weather"] | "")[0]) {
      strlcpy(out.lastError, "高德实况缺少温度或天气描述", sizeof(out.lastError));
      return false;
    }
    out.hasHumidity = live.containsKey("humidity");
    out.humidityPct = String(live["humidity"] | "0").toFloat();
    const char* desc = live["weather"] | "多云";
    strlcpy(out.description, desc, sizeof(out.description));
    out.icon = mapChineseWeatherToIcon(desc, currentIsNight());
    const char* wp = live["windpower"] | "";
    if (!wp[0]) {
      strlcpy(out.windText, "微风", sizeof(out.windText));
    } else {
      // 高德常返回 "≤3"，把缺字符号 ≤ 规范化为 "<=" 避免屏幕上出现豆腐块
      String norm(wp);
      norm.replace("≤", "<=");
      norm.replace("≥", ">=");
      snprintf(out.windText, sizeof(out.windText), "%s级", norm.c_str());
    }
    const char* city = live["city"] | "";
    if (city[0]) strlcpy(out.cityName, city, sizeof(out.cityName));
  }

  {
    StaticJsonDocument<192> f;
    f["forecasts"][0]["casts"][0]["dayweather"] = true;
    f["forecasts"][0]["casts"][0]["daytemp"] = true;
    f["forecasts"][0]["casts"][0]["nighttemp"] = true;
    DynamicJsonDocument doc(1536);
    String err;
    int dummyTls = 0;
    String url = base + "weather/weatherInfo?extensions=all&city=" + adcode + "&key=" + cfg.amapKey;
    if (httpsGetJsonFiltered(url, caPem, f, doc, dummyTls, err, 8000UL)) {
      JsonArray casts = doc["forecasts"][0]["casts"];
      for (int i = 0; i < 3 && i < static_cast<int>(casts.size()); ++i) {
        JsonObject c = casts[i];
        float low, high;
        const char* description = c["dayweather"] | "";
        if (!description[0] || !parseAmapTemp(c["nighttemp"] | "", low) ||
            !parseAmapTemp(c["daytemp"] | "", high)) continue;
        out.forecast[i].valid = true;
        strlcpy(out.forecast[i].dayLabel, relativeDayLabel(i), sizeof(out.forecast[i].dayLabel));
        out.forecast[i].icon = mapChineseWeatherToIcon(description, false);
        out.forecast[i].lowC = static_cast<int16_t>(roundf(low));
        out.forecast[i].highC = static_cast<int16_t>(roundf(high));
      }
    }
  }
  out.valid = true;
  out.lastError[0] = '\0';
  return true;
}

bool WeatherService::fetchMoji(const WeatherConfig& cfg, const char* caPem, WeatherState& out) {
  if (!WeatherConfig::isMojiPage(cfg.mojiUrl)) {
    strlcpy(out.lastError, "请填写 https://tianqi.moji.com/weather/ 地址", sizeof(out.lastError));
    return false;
  }
  WiFiClientSecure client;
  client.setCACert(caPem);
  client.setHandshakeTimeout(8);
  HTTPClient http;
  http.setUserAgent("ESP32WeatherClock/2.0");
  http.setConnectTimeout(6000);
  http.setTimeout(8000);
  http.useHTTP10(true);
  out.tlsErrorCode = 0;

  if (!http.begin(client, cfg.mojiUrl)) {
    strlcpy(out.lastError, "墨迹 HTTPS 初始化失败", sizeof(out.lastError));
    return false;
  }
  int code = http.GET();
  if (code != 200) {
    char detail[96] = {0};
    int tls = client.lastError(detail, sizeof(detail));
    out.tlsErrorCode = tls;
    snprintf(out.lastError,
             sizeof(out.lastError),
             (code < 0 && tls != 0) ? "墨迹 TLS 校验失败(%d)" : "墨迹请求失败(%d)",
             (code < 0 && tls != 0) ? tls : code);
    http.end();
    return false;
  }

  // 流式分块读取 + 滑窗解析，严禁把 65 KB HTML 一次性载入堆内存
  MojiStreamParser parser;
  parser.reset();
  WiFiClient* stream = http.getStreamPtr();
  uint32_t started = millis();
  size_t totalRead = 0;
  char chunk[512];
  while ((http.connected() || stream->available()) &&
         totalRead < 65536U &&
         (millis() - started) < 10000UL) {
    int avail = stream->available();
    if (avail > 0) {
      size_t want = static_cast<size_t>(avail) > sizeof(chunk) ? sizeof(chunk) : static_cast<size_t>(avail);
      size_t got = stream->readBytes(chunk, want);
      if (got > 0) {
        parser.feed(chunk, got);
        totalRead += got;
      }
    } else {
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }
  http.end();
  return parser.finish(out, currentIsNight());
}

}  // namespace net

#include "web_server.h"
#include "latency.h"
#include "cpu_monitor.h"
#include "hardware/board_pins.h"
#include "net/weather_root_cas_generated.h"
#include "ui/ui_schedule.h"
#include "web_assets.h"
#include <ArduinoJson.h>
#include <WiFi.h>
#include <time.h>

ClockWebServer::ClockWebServer(HardwareManager& hardware,
                               clock_alarm::AlarmService& alarmService,
                               net::NetworkManager& network,
                               net::WeatherService& weather,
                               storage::HistoryService& history,
                               ota::OtaService& ota,
                               ui::UiManager& uiManager,
                               uint16_t port)
    : hardware_(hardware),
      alarmService_(alarmService),
      network_(network),
      weather_(weather),
      history_(history),
      ota_(ota),
      uiManager_(uiManager),
      server_(port) {}

void ClockWebServer::begin() {
  if (started_) return;

  startCpuMonitor();
#ifdef CLOCK_LATENCY
  latency::attach(server_);
#endif
  server_.on("/api/system/info", HTTP_GET, [this]() { sendSystemInfo(); });
  server_.on("/api/ui/config", HTTP_GET, [this]() { sendUiConfig(); });
  server_.on("/api/ui/config", HTTP_POST, [this]() { handleUpdateUiConfig(); });
  server_.on("/api/ui/preview", HTTP_POST, [this]() { handleUiPreview(); });

  server_.on("/api/network/status", HTTP_GET, [this]() { sendNetworkStatus(); });
  server_.on("/api/network/scan", HTTP_GET, [this]() { handleNetworkScan(); });
  server_.on("/api/network/wifi", HTTP_POST, [this]() { handleSaveWifi(); });
  server_.on("/api/network/portal", HTTP_POST, [this]() { handlePortalQr(); });

  server_.on("/api/weather/config", HTTP_GET, [this]() { sendWeatherConfig(); });
  server_.on("/api/weather/config", HTTP_POST, [this]() { handleUpdateWeatherConfig(); });
  server_.on("/api/weather/refresh", HTTP_POST, [this]() { handleWeatherRefresh(); });
  server_.on("/api/weather/ca", HTTP_POST, [this]() { handleUpdateCustomCa(); });

  server_.on("/api/history/status", HTTP_GET, [this]() { sendHistoryStatus(); });
  server_.on("/api/history/config", HTTP_POST, [this]() { handleUpdateHistoryConfig(); });
  server_.on("/api/history/probe", HTTP_POST, [this]() { handleHistoryProbe(); });
  server_.on("/api/history/ram", HTTP_GET, [this]() { history_.sendRamJson(server_); });
  server_.on("/api/history/files", HTTP_GET, [this]() { history_.sendFilesJson(server_); });
  server_.on("/api/history/chunk", HTTP_GET, [this]() {
    history_.sendCsvChunk(server_, server_.arg("path"), server_.arg("offset"));
  });
  server_.on("/api/history/read", HTTP_GET, [this]() {
    history_.sendCsvPreview(server_, server_.arg("path"), server_.arg("begin"), server_.arg("end"));
  });
  server_.on("/api/history/download", HTTP_GET, [this]() {
    history_.sendCsvDownload(server_, server_.arg("path"));
  });

  server_.on("/api/ota/status", HTTP_GET, [this]() { sendOtaStatus(); });
  server_.on("/api/ota/confirm", HTTP_POST, [this]() { handleOtaConfirm(); });
  server_.on("/api/ota/rollback", HTTP_POST, [this]() { handleOtaRollback(); });
  server_.on("/api/ota/start", HTTP_POST, [this]() { ota_.start(server_); });
  server_.on("/api/ota/resume", HTTP_POST, [this]() { ota_.resume(server_); });
  server_.on("/api/ota/chunk", HTTP_POST,
             [this]() { ota_.commitChunk(server_); },
             [this]() { ota_.receiveChunk(server_); });
  server_.on("/api/ota/finish", HTTP_POST, [this]() { ota_.finish(server_); });

  server_.on("/api/buzzer/status", HTTP_GET, [this]() { sendBuzzerStatus(); });
  server_.on("/api/buzzer/test", HTTP_POST, [this]() { handleBuzzerTest(); });
  server_.on("/api/buzzer/stop", HTTP_POST, [this]() { handleBuzzerStop(); });

  server_.on("/api/alarm/config", HTTP_GET, [this]() { sendAlarmConfig(); });
  server_.on("/api/alarm/config", HTTP_POST, [this]() { handleUpdateAlarmConfig(); });

  // 常见手机强制门户探测路径统一跳转至配网首页（仅在开放热点模式生效）
  auto redirectPortal = [this]() {
    if (network_.isApActive()) {
      server_.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/");
      server_.send(302, "text/plain", "Redirecting to setup portal");
    } else {
      server_.send(204);
    }
  };
  server_.on("/generate_204", HTTP_GET, redirectPortal);
  server_.on("/hotspot-detect.html", HTTP_GET, redirectPortal);
  server_.on("/ncsi.txt", HTTP_GET, redirectPortal);
  server_.on("/connecttest.txt", HTTP_GET, redirectPortal);

  server_.onNotFound([this]() {
    String uri = server_.uri();
    if (uri.startsWith("/api/")) {
      server_.send(404, "application/json; charset=utf-8", "{\"error\":\"not_found\"}");
      return;
    }
    if (uri == "/" || uri.isEmpty()) {
      sendEmbeddedAsset("/index.html");
      return;
    }
    if (findWebAsset(uri.c_str()) != nullptr) {
      sendEmbeddedAsset(uri.c_str());
      return;
    }
    sendEmbeddedAsset("/index.html");
  });

  // 提前注册 If-None-Match 以便静态资源 304 协商缓存生效
  static const char* kCollectedHeaders[] = {"If-None-Match", "Content-Type"};
  server_.collectHeaders(kCollectedHeaders, 2);
  // 若构建中间件未命中 Arduino 解析单元，必须链接失败，不能悄悄恢复无限等待。
  clockBoundedParser();
  // false 只取消无客户端时的等待，避免每次 webServer.tick() 都睡眠；由 loop 末尾让出 CPU。
  server_.enableDelay(false);
  server_.begin();
  started_ = true;
}

void ClockWebServer::tick() {
  if (!started_) return;
  ota_.clearRequest();
#ifdef CLOCK_LATENCY
  latency::pollStart();
#endif
  server_.handleClient();
#ifdef CLOCK_LATENCY
  latency::pollEnd();
#endif
}

void ClockWebServer::sendEmbeddedAsset(const char* route) {
  const WebAssetEntry* asset = findWebAsset(route);
  if (!asset) {
    server_.send(404, "text/plain; charset=utf-8", "Asset not found");
    return;
  }
  // 只有带内容哈希的 Vite 资源可跳过协商，入口仍要及时发现升级后的文件名。
  server_.sendHeader("ETag", asset->etag);
  server_.sendHeader("Cache-Control", strncmp(route, "/assets/", 8) == 0
      ? "private, max-age=31536000, immutable" : "no-cache");
  if (server_.header("If-None-Match") == asset->etag) {
    server_.send(304);
    return;
  }
  server_.sendHeader("Content-Encoding", "gzip");
  server_.send_P(200,
                 asset->mimeType,
                 reinterpret_cast<const char*>(asset->gzipData),
                 asset->gzipLength);
}

String ClockWebServer::buildUiStateJson() const {
  StaticJsonDocument<512> doc;
  const ui::UiConfig& cfg = uiManager_.config();
  ui::UiRuntimeState rt = uiManager_.runtime();

  JsonObject cfgObj = doc.createNestedObject("config");
  cfgObj["appearanceMode"] = ui::appearanceModeToString(cfg.appearanceMode);
  cfgObj["lightStartMinutes"] = cfg.lightStartMinutes;
  cfgObj["darkStartMinutes"] = cfg.darkStartMinutes;
  cfgObj["fallbackTheme"] = ui::themeKindToString(cfg.fallbackTheme);
  cfgObj["autoBrightness"] = cfg.autoBrightness;
  cfgObj["dayBrightness"] = cfg.dayBrightness;
  cfgObj["nightBrightness"] = cfg.nightBrightness;
  cfgObj["showSeconds"] = cfg.showSeconds;
  cfgObj["use24Hour"] = cfg.use24Hour;

  JsonObject rtObj = doc.createNestedObject("runtime");
  rtObj["resolvedTheme"] = ui::themeKindToString(rt.resolvedTheme);
  rtObj["timeSynced"] = rt.timeSynced;
  rtObj["currentMinutes"] = rt.currentMinutes;
  rtObj["appliedBrightness"] = rt.appliedBrightness;
  rtObj["previewActive"] = rt.previewActive;
  rtObj["previewRemainingSeconds"] = rt.previewRemainingSeconds;

  String body;
  serializeJson(doc, body);
  return body;
}

void ClockWebServer::sendUiConfig() {
  server_.send(200, "application/json; charset=utf-8", buildUiStateJson());
}

void ClockWebServer::handleUpdateUiConfig() {
  if (!server_.hasArg("plain")) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"missing_body\"}");
    return;
  }
  StaticJsonDocument<512> doc;
  if (deserializeJson(doc, server_.arg("plain")) || !doc.is<JsonObject>()) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_json\"}");
    return;
  }
  ui::UiConfig next = uiManager_.config();
  if (doc.containsKey("appearanceMode") &&
      !ui::parseAppearanceMode(doc["appearanceMode"].as<const char*>(), next.appearanceMode)) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_appearance_mode\"}");
    return;
  }
  if (doc.containsKey("lightStartMinutes")) {
    int val = doc["lightStartMinutes"].as<int>();
    if (val < 0 || val > 1439) {
      server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_light_start\"}");
      return;
    }
    next.lightStartMinutes = static_cast<uint16_t>(val);
  }
  if (doc.containsKey("darkStartMinutes")) {
    int val = doc["darkStartMinutes"].as<int>();
    if (val < 0 || val > 1439) {
      server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_dark_start\"}");
      return;
    }
    next.darkStartMinutes = static_cast<uint16_t>(val);
  }
  if (doc.containsKey("fallbackTheme") &&
      !ui::parseThemeKind(doc["fallbackTheme"].as<const char*>(), next.fallbackTheme)) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_fallback_theme\"}");
    return;
  }
  if (doc.containsKey("autoBrightness")) next.autoBrightness = doc["autoBrightness"].as<bool>();
  if (doc.containsKey("dayBrightness")) {
    int val = doc["dayBrightness"].as<int>();
    if (val < ui::kMinSafeBrightness || val > ui::kMaxSafeBrightness) {
      server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_day_brightness\"}");
      return;
    }
    next.dayBrightness = static_cast<uint16_t>(val);
  }
  if (doc.containsKey("nightBrightness")) {
    int val = doc["nightBrightness"].as<int>();
    if (val < ui::kMinSafeBrightness || val > ui::kMaxSafeBrightness) {
      server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_night_brightness\"}");
      return;
    }
    next.nightBrightness = static_cast<uint16_t>(val);
  }
  if (doc.containsKey("showSeconds")) next.showSeconds = doc["showSeconds"].as<bool>();
  if (doc.containsKey("use24Hour")) next.use24Hour = doc["use24Hour"].as<bool>();

  uiManager_.updateConfig(next);
  server_.send(200, "application/json; charset=utf-8", buildUiStateJson());
}

void ClockWebServer::handleUiPreview() {
  if (!server_.hasArg("plain")) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"missing_body\"}");
    return;
  }
  StaticJsonDocument<256> doc;
  if (deserializeJson(doc, server_.arg("plain")) || !doc.is<JsonObject>()) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_json\"}");
    return;
  }
  bool hasTheme = false;
  ui::ThemeKind theme = ui::ThemeKind::Dark;
  if (doc.containsKey("theme")) {
    if (doc["theme"].isNull()) {
      uiManager_.clearPreview();
      server_.send(200, "application/json; charset=utf-8", buildUiStateJson());
      return;
    }
    if (!ui::parseThemeKind(doc["theme"].as<const char*>(), theme)) {
      server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_theme\"}");
      return;
    }
    hasTheme = true;
  }
  bool hasBrightness = false;
  uint16_t brightness = ui::kDefaultDayBrightness;
  if (doc.containsKey("brightness") && !doc["brightness"].isNull()) {
    int val = doc["brightness"].as<int>();
    if (val < ui::kMinSafeBrightness || val > ui::kMaxSafeBrightness) {
      server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_brightness\"}");
      return;
    }
    hasBrightness = true;
    brightness = static_cast<uint16_t>(val);
  }
  uint16_t durationSec = 30U;
  if (doc.containsKey("durationSeconds")) {
    int val = doc["durationSeconds"].as<int>();
    if (val > 0) durationSec = static_cast<uint16_t>(val > 60 ? 60 : val);
  }
  if (!hasTheme && !hasBrightness) uiManager_.clearPreview();
  else uiManager_.setPreview(hasTheme, theme, hasBrightness, brightness, durationSec);
  server_.send(200, "application/json; charset=utf-8", buildUiStateJson());
}

void ClockWebServer::sendNetworkStatus() {
  net::NetworkStatus s = network_.status();
  StaticJsonDocument<1280> doc;
  // 列表只暴露连接所需的名称和是否设密；切换时由固件读取对应凭据。
  JsonArray saved = doc.createNestedArray("savedNetworks");
  for (size_t i = 0; i < network_.savedCount(); ++i) {
    JsonObject item = saved.createNestedObject();
    item["ssid"] = network_.savedSsid(i);
    item["hasPassword"] = network_.savedHasPassword(i);
  }
  doc["configured"] = s.configured;
  doc["connected"] = s.connected;
  doc["apActive"] = s.apActive;
  doc["showingQr"] = s.showingQr;
  doc["ntpConfigured"] = s.ntpConfigured;
  doc["timeSynced"] = s.timeSynced;
  doc["rssi"] = s.rssi;
  doc["ssid"] = s.ssid;
  doc["hasPassword"] = s.hasPassword;
  doc["ip"] = s.ip;
  doc["apSsid"] = s.apSsid;
  doc["apIp"] = s.apIp;
  doc["qrPayload"] = s.qrPayload;
  if (s.timeSynced) {
    time_t now = time(nullptr);
    struct tm info;
    localtime_r(&now, &info);
    char tbuf[24];
    snprintf(tbuf, sizeof(tbuf), "%04d-%02d-%02d %02d:%02d:%02d",
             info.tm_year + 1900, info.tm_mon + 1, info.tm_mday,
             info.tm_hour, info.tm_min, info.tm_sec);
    doc["localTime"] = tbuf;
  } else {
    doc["localTime"] = nullptr;
  }
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json; charset=utf-8", body);
}

void ClockWebServer::handleNetworkScan() {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_FAILED) {
    WiFi.scanNetworks(true);
    server_.send(202, "application/json; charset=utf-8", "{\"scanning\":true,\"networks\":[]}");
    return;
  }
  if (n == WIFI_SCAN_RUNNING) {
    server_.send(202, "application/json; charset=utf-8", "{\"scanning\":true,\"networks\":[]}");
    return;
  }
  DynamicJsonDocument doc(2048);
  doc["scanning"] = false;
  JsonArray arr = doc.createNestedArray("networks");
  int added = 0;
  for (int i = 0; i < n && added < 20; ++i) {
    String name = WiFi.SSID(i);
    if (name.isEmpty()) continue;
    bool dup = false;
    for (JsonObject existing : arr) {
      if (existing["ssid"] == name) {
        dup = true;
        break;
      }
    }
    if (dup) continue;
    JsonObject item = arr.createNestedObject();
    item["ssid"] = name;
    item["rssi"] = WiFi.RSSI(i);
    item["secured"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    ++added;
  }
  WiFi.scanDelete();
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json; charset=utf-8", body);
}

void ClockWebServer::handleSaveWifi() {
  if (!server_.hasArg("plain")) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"missing_body\"}");
    return;
  }
  StaticJsonDocument<256> doc;
  if (deserializeJson(doc, server_.arg("plain")) || !doc.is<JsonObject>()) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_json\"}");
    return;
  }
  String ssid = doc["ssid"] | "";
  if (ssid.isEmpty() || ssid.length() > 32 || ssid.length() != strlen(ssid.c_str())) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_wifi_credentials\"}");
    return;
  }
  // 旧管理页没有 action，仍按保存处理；显式未知动作不得改写现有密码。
  const String action = doc.containsKey("action") ? (doc["action"] | "") : "save";
  bool accepted = false;
  if (action == "connect") {
    accepted = network_.connectSaved(ssid);
  } else if (action == "forget") {
    accepted = network_.forgetSaved(ssid);
  } else if (action == "save") {
    if (network_.savedCount() >= net::WifiProfiles::kCapacity) {
      bool known = false;
      for (size_t i = 0; i < network_.savedCount(); ++i) {
        if (network_.savedSsid(i) == ssid) known = true;
      }
      if (!known) {
        server_.send(400, "application/json; charset=utf-8", "{\"error\":\"wifi_limit\"}");
        return;
      }
    }
    accepted = network_.saveCredentials(ssid, doc["password"] | "", doc["keepExistingPassword"] | false);
  }
  if (!accepted) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_wifi_credentials\"}");
    return;
  }
  sendNetworkStatus();
}

void ClockWebServer::handlePortalQr() {
  if (!server_.hasArg("plain")) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"missing_body\"}");
    return;
  }
  StaticJsonDocument<128> doc;
  if (deserializeJson(doc, server_.arg("plain")) || !doc.is<JsonObject>()) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_json\"}");
    return;
  }
  bool showQr = doc["showQr"] | false;
  uint16_t dur = static_cast<uint16_t>(doc["durationSeconds"] | 60);
  if (showQr) network_.showQrOverlay(dur);
  else network_.hideQrOverlay();
  uiManager_.tick(true);
  sendNetworkStatus();
}

String ClockWebServer::buildWeatherStateJson() const {
  net::WeatherConfig cfg = weather_.config();
  net::WeatherState ws = weather_.state();
  DynamicJsonDocument doc(2048);

  JsonObject cfgObj = doc.createNestedObject("config");
  cfgObj["provider"] = net::weatherProviderToString(cfg.provider);
  cfgObj["cityName"] = cfg.cityName;
  cfgObj["latitude"] = cfg.latitude;
  cfgObj["longitude"] = cfg.longitude;
  size_t klen = strlen(cfg.amapKey);
  cfgObj["hasAmapKey"] = klen > 0;
  cfgObj["amapKeyMask"] = klen >= 4 ? String("****") + (cfg.amapKey + klen - 4) : (klen > 0 ? "****" : "");
  cfgObj["tencentProvince"] = cfg.tencentProvince;
  cfgObj["tencentCity"] = cfg.tencentCity;
  cfgObj["tencentCounty"] = cfg.tencentCounty;
  cfgObj["hasCustomCa"] = weather_.hasCustomCa();
  cfgObj["builtinRootCaCount"] = static_cast<unsigned>(net::kWeatherRootCasCount);

  JsonObject stObj = doc.createNestedObject("state");
  stObj["valid"] = ws.valid;
  stObj["loading"] = ws.loading;
  stObj["provider"] = net::weatherProviderToString(ws.provider);
  stObj["cityName"] = ws.cityName;
  stObj["tempC"] = ws.tempC;
  stObj["icon"] = ui::weatherIconToString(ws.icon);
  stObj["hasHumidity"] = ws.hasHumidity;
  stObj["humidityPct"] = ws.humidityPct;
  stObj["hasPressure"] = ws.hasPressure;
  stObj["pressureKpa"] = ws.pressureKpa;
  stObj["description"] = ws.description;
  stObj["windText"] = ws.windText;
  stObj["updatedEpoch"] = ws.updatedEpoch;
  stObj["lastError"] = ws.lastError;
  stObj["tlsErrorCode"] = ws.tlsErrorCode;
  stObj["usedCustomCa"] = ws.usedCustomCa;

  JsonArray fc = stObj.createNestedArray("forecast");
  for (int i = 0; i < 3; ++i) {
    JsonObject item = fc.createNestedObject();
    item["valid"] = ws.forecast[i].valid;
    item["dayLabel"] = ws.forecast[i].dayLabel;
    item["icon"] = ui::weatherIconToString(ws.forecast[i].icon);
    item["lowC"] = ws.forecast[i].lowC;
    item["highC"] = ws.forecast[i].highC;
  }

  String body;
  serializeJson(doc, body);
  return body;
}

void ClockWebServer::sendWeatherConfig() {
  server_.send(200, "application/json; charset=utf-8", buildWeatherStateJson());
}

void ClockWebServer::handleUpdateWeatherConfig() {
  if (!server_.hasArg("plain")) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"missing_body\"}");
    return;
  }
  StaticJsonDocument<768> doc;
  if (deserializeJson(doc, server_.arg("plain")) || !doc.is<JsonObject>()) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_json\"}");
    return;
  }
  net::WeatherConfig next;
  if (!weather_.readConfig(next)) {
    server_.send(503, "application/json; charset=utf-8", "{\"error\":\"weather_busy\"}");
    return;
  }
  if (doc.containsKey("provider") &&
      !net::parseWeatherProvider(doc["provider"].as<const char*>(), next.provider)) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_provider\"}");
    return;
  }
  if (doc.containsKey("cityName")) strlcpy(next.cityName, doc["cityName"] | "", sizeof(next.cityName));
  if (doc.containsKey("latitude")) next.latitude = doc["latitude"].as<double>();
  if (doc.containsKey("longitude")) next.longitude = doc["longitude"].as<double>();
  const char* key = doc["amapKey"] | "";
  if (doc["clearAmapKey"] | false) next.amapKey[0] = '\0';
  else if (*key) strlcpy(next.amapKey, key, sizeof(next.amapKey));

  // 字段缺省时沿用 readConfig 快照；例如传空 tencentCounty 才清除区县。
  auto region = [&](const char* field, char (&dest)[64]) {
    if (!doc.containsKey(field)) return true;
    JsonString value = doc[field].as<JsonString>();
    if (!value) return false;
    const char* start = value.c_str();
    const char* end = start + value.size();
    while (start < end && *start == ' ') ++start;
    while (end > start && end[-1] == ' ') --end;
    if (end - start >= sizeof(dest)) return false;
    for (const char* p = start; p < end;) {
      const uint8_t lead = *p++;
      if (lead < 32 || lead == 127) return false;
      if (lead < 128) continue;
      if (lead < 0xc2 || lead > 0xf4) return false;
      int count = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
      if (end - p < count) return false;
      // 排除 C1 控制符、过长编码、代理区和超出 Unicode 范围的码点。
      const uint8_t second = *p;
      if (((lead == 0xc2 || lead == 0xe0) && second < 0xa0) || (lead == 0xed && second >= 0xa0) ||
          (lead == 0xf0 && second < 0x90) || (lead == 0xf4 && second >= 0x90)) return false;
      while (count--) if ((*p++ & 0xc0) != 0x80) return false;
    }
    memcpy(dest, start, end - start);
    dest[end - start] = '\0';
    return true;
  };
  if (!region("tencentProvince", next.tencentProvince) || !region("tencentCity", next.tencentCity) ||
      !region("tencentCounty", next.tencentCounty) || next.needsRegion() ||
      !(next.latitude >= -90 && next.latitude <= 90 && next.longitude >= -180 && next.longitude <= 180)) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_weather_config\"}");
    return;
  }
  if (!weather_.updateConfig(next)) {
    server_.send(500, "application/json; charset=utf-8", "{\"error\":\"weather_storage_failed\"}");
    return;
  }
  sendWeatherConfig();
}

void ClockWebServer::handleWeatherRefresh() {
  weather_.requestRefresh();
  sendWeatherConfig();
}

void ClockWebServer::handleUpdateCustomCa() {
  if (!server_.hasArg("plain")) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"missing_body\"}");
    return;
  }
  DynamicJsonDocument doc(4608);
  if (deserializeJson(doc, server_.arg("plain")) || !doc.is<JsonObject>()) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_json\"}");
    return;
  }
  if (!doc.containsKey("pem") || doc["pem"].isNull() || String(doc["pem"] | "").length() == 0) {
    weather_.clearCustomCa();
    sendWeatherConfig();
    return;
  }
  String pem = doc["pem"].as<String>();
  String err;
  if (!weather_.saveCustomCa(pem, err)) {
    StaticJsonDocument<256> res;
    res["error"] = err;
    String body;
    serializeJson(res, body);
    server_.send(400, "application/json; charset=utf-8", body);
    return;
  }
  sendWeatherConfig();
}

String ClockWebServer::buildHistoryStatusJson(const char* extraError) const {
  storage::HistoryStatus hs = history_.status();
  StaticJsonDocument<512> doc;
  if (extraError && extraError[0] != '\0') {
    doc["error"] = extraError;
  }
  doc["writeEnabled"] = hs.writeEnabled;
  doc["intervalSec"] = hs.intervalSec;
  doc["probeOk"] = hs.probeOk;
  doc["probeEpoch"] = hs.probeEpoch;
  doc["probeMsg"] = hs.probeMsg;
  doc["writeFaulted"] = hs.writeFaulted;
  doc["lastWriteError"] = hs.lastWriteError;
  doc["lastWriteEpoch"] = hs.lastWriteEpoch;
  doc["ramCount"] = hs.ramCount;
  doc["tfMounted"] = hs.tfMounted;
  doc["tfReadOnly"] = hs.tfReadOnly;
  doc["currentLogPath"] = hs.currentLogPath;
  doc["currentLogBytes"] = hs.currentLogBytes;
  doc["maxFileBytes"] = hs.maxFileBytes;
  String body;
  serializeJson(doc, body);
  return body;
}

void ClockWebServer::sendHistoryStatus() {
  server_.send(200, "application/json; charset=utf-8", buildHistoryStatusJson());
}

void ClockWebServer::handleUpdateHistoryConfig() {
  if (!server_.hasArg("plain")) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"missing_body\"}");
    return;
  }
  StaticJsonDocument<256> doc;
  if (deserializeJson(doc, server_.arg("plain")) || !doc.is<JsonObject>()) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_json\"}");
    return;
  }
  bool hasWriteEnabled = doc.containsKey("writeEnabled");
  bool writeEnabled = doc["writeEnabled"] | false;
  bool hasInterval = doc.containsKey("intervalSec");
  uint32_t intervalSec = doc["intervalSec"] | storage::kHistoryDefaultIntervalSec;
  String err;
  if (!history_.updateConfig(hasWriteEnabled, writeEnabled, hasInterval, intervalSec, err)) {
    StaticJsonDocument<256> res;
    res["error"] = err;
    String body;
    serializeJson(res, body);
    server_.send(400, "application/json; charset=utf-8", body);
    return;
  }
  sendHistoryStatus();
}

void ClockWebServer::handleHistoryProbe() {
  String err;
  if (!history_.runProbe(err)) {
    server_.send(400, "application/json; charset=utf-8", buildHistoryStatusJson(err.c_str()));
    return;
  }
  sendHistoryStatus();
}

String ClockWebServer::buildOtaStatusJson(const char* extraError) const {
  ota::OtaStatus os = ota_.status();
  StaticJsonDocument<512> doc;
  if (extraError && extraError[0] != '\0') {
    doc["error"] = extraError;
  }
  doc["firmwareVersion"] = CLOCK_V2_VERSION;
  doc["runningPartition"] = os.runningPartition;
  doc["targetPartition"] = os.targetPartition;
  doc["targetSlotBytes"] = os.targetSlotBytes;
  doc["canRollBack"] = os.canRollBack;
  doc["rollbackVersion"] = os.rollbackVersion;
  doc["pendingVerify"] = os.pendingVerify;
  doc["confirmRemainingSec"] = os.confirmRemainingSec;
  doc["busy"] = os.busy;
  doc["rebooting"] = os.rebooting;
  doc["writtenBytes"] = os.writtenBytes;
  doc["expectedBytes"] = os.expectedBytes;
  doc["lastError"] = os.lastError;
  String body;
  serializeJson(doc, body);
  return body;
}

void ClockWebServer::sendOtaStatus() {
  server_.send(200, "application/json; charset=utf-8", buildOtaStatusJson());
}

void ClockWebServer::handleOtaConfirm() {
  String err;
  if (!ota_.confirmCurrentApp(err)) {
    server_.send(400, "application/json; charset=utf-8", buildOtaStatusJson(err.c_str()));
    return;
  }
  sendOtaStatus();
}

void ClockWebServer::handleOtaRollback() {
  String err;
  if (!ota_.triggerRollback(err)) {
    server_.send(400, "application/json; charset=utf-8", buildOtaStatusJson(err.c_str()));
    return;
  }
  sendOtaStatus();
}

String ClockWebServer::buildBuzzerStatusJson(const char* extraError) const {
  BuzzerStatus bs = hardware_.buzzer().status();
  AlarmRuntimeStatus ar = alarmService_.runtime();
  StaticJsonDocument<384> doc;
  if (extraError && extraError[0] != '\0') {
    doc["error"] = extraError;
  }
  doc["enabled"] = bs.enabled;
  doc["active"] = bs.active;
  doc["pin"] = bs.pin;
  doc["channel"] = bs.channel;
  doc["freqHz"] = bs.freqHz;
  doc["pattern"] = buzzer::patternName(bs.pattern);
  doc["reason"] = ar.reason;
  doc["elapsedMs"] = bs.elapsedMs;
  doc["totalMs"] = bs.totalMs;
  String body;
  serializeJson(doc, body);
  return body;
}

void ClockWebServer::sendBuzzerStatus() {
  server_.send(200, "application/json; charset=utf-8", buildBuzzerStatusJson());
}

void ClockWebServer::handleBuzzerTest() {
  buzzer::Pattern pattern = buzzer::Pattern::BootShort;
  if (server_.hasArg("plain") && server_.arg("plain").length() > 0) {
    StaticJsonDocument<256> doc;
    if (deserializeJson(doc, server_.arg("plain")) || !doc.is<JsonObject>()) {
      server_.send(400, "application/json; charset=utf-8", buildBuzzerStatusJson("invalid_json"));
      return;
    }
    if (doc.containsKey("pattern")) {
      const char* name = doc["pattern"] | "";
      if (strcmp(name, "custom") == 0) {
        buzzer::StepConfig cfg;
        cfg.freqHz = doc["freqHz"] | buzzer::kDefaultFreqHz;
        cfg.onMs = doc["onMs"] | 100U;
        cfg.offMs = doc["offMs"] | 100U;
        cfg.beeps = doc["beeps"] | 1U;
        cfg.pauseMs = doc["pauseMs"] | 1000U;
        cfg.cycles = doc["cycles"] | 1U;
        if (!hardware_.buzzer().playCustom(cfg)) {
          server_.send(400, "application/json; charset=utf-8", buildBuzzerStatusJson("invalid_custom_beep"));
          return;
        }
        alarmService_.notifyManualTrigger("manual");
        sendBuzzerStatus();
        return;
      }
      if (!buzzer::parsePattern(name, pattern)) {
        server_.send(400, "application/json; charset=utf-8", buildBuzzerStatusJson("invalid_pattern"));
        return;
      }
    }
  }
  if (!hardware_.buzzer().playPattern(pattern)) {
    server_.send(503, "application/json; charset=utf-8", buildBuzzerStatusJson("buzzer_unavailable"));
    return;
  }
  alarmService_.notifyManualTrigger("manual");
  sendBuzzerStatus();
}

void ClockWebServer::handleBuzzerStop() {
  hardware_.buzzer().stop();
  alarmService_.notifyStopped();
  sendBuzzerStatus();
}

String ClockWebServer::buildAlarmConfigJson(const char* extraError) const {
  const clock_alarm::AlarmConfig& cfg = alarmService_.config();
  AlarmRuntimeStatus rt = alarmService_.runtime();
  StaticJsonDocument<1024> doc;
  if (extraError && extraError[0] != '\0') {
    doc["error"] = extraError;
  }
  JsonObject cfgObj = doc.createNestedObject("config");
  cfgObj["chimeEnabled"] = cfg.chimeEnabled;
  cfgObj["chimeStartHour"] = cfg.chimeStartHour;
  cfgObj["chimeEndHour"] = cfg.chimeEndHour;
  JsonArray list = cfgObj.createNestedArray("alarms");
  for (size_t i = 0; i < cfg.alarmCount; ++i) {
    JsonObject item = list.createNestedObject();
    item["enabled"] = cfg.alarms[i].enabled;
    item["hour"] = cfg.alarms[i].hour;
    item["minute"] = cfg.alarms[i].minute;
    item["daysMask"] = cfg.alarms[i].daysMask;
  }

  JsonObject rtObj = doc.createNestedObject("runtime");
  rtObj["timeSynced"] = rt.timeSynced;
  rtObj["localTime"] = rt.timeSynced ? rt.localTime : "";
  rtObj["ringing"] = rt.ringing;
  rtObj["reason"] = rt.reason;
  rtObj["pattern"] = rt.pattern;

  String body;
  serializeJson(doc, body);
  return body;
}

void ClockWebServer::sendAlarmConfig() {
  server_.send(200, "application/json; charset=utf-8", buildAlarmConfigJson());
}

void ClockWebServer::handleUpdateAlarmConfig() {
  if (!server_.hasArg("plain")) {
    server_.send(400, "application/json; charset=utf-8", buildAlarmConfigJson("missing_body"));
    return;
  }
  StaticJsonDocument<1024> doc;
  if (deserializeJson(doc, server_.arg("plain")) || !doc.is<JsonObject>()) {
    server_.send(400, "application/json; charset=utf-8", buildAlarmConfigJson("invalid_json"));
    return;
  }
  clock_alarm::AlarmConfig next = alarmService_.config();
  if (doc.containsKey("chimeEnabled")) {
    next.chimeEnabled = doc["chimeEnabled"].as<bool>();
  }
  if (doc.containsKey("chimeStartHour")) {
    int h = doc["chimeStartHour"].as<int>();
    if (h < 0 || h > 23) {
      server_.send(400, "application/json; charset=utf-8", buildAlarmConfigJson("invalid_chime_start"));
      return;
    }
    next.chimeStartHour = static_cast<uint8_t>(h);
  }
  if (doc.containsKey("chimeEndHour")) {
    int h = doc["chimeEndHour"].as<int>();
    if (h < 0 || h > 23) {
      server_.send(400, "application/json; charset=utf-8", buildAlarmConfigJson("invalid_chime_end"));
      return;
    }
    next.chimeEndHour = static_cast<uint8_t>(h);
  }
  if (doc.containsKey("alarms")) {
    JsonArray arr = doc["alarms"].as<JsonArray>();
    if (arr.isNull() || arr.size() > clock_alarm::kMaxAlarms) {
      server_.send(400, "application/json; charset=utf-8", buildAlarmConfigJson("invalid_alarms"));
      return;
    }
    // 省略 alarms 表示只改报时；传入 [] 则清空，不能继承旧槽位的字段。
    next.alarmCount = static_cast<uint8_t>(arr.size());
    for (size_t i = 0; i < next.alarmCount; ++i) {
      JsonObject obj = arr[i].as<JsonObject>();
      if (obj.isNull() || !obj["enabled"].is<bool>() || !obj["hour"].is<int>() ||
          !obj["minute"].is<int>() || !obj["daysMask"].is<int>()) {
        server_.send(400, "application/json; charset=utf-8", buildAlarmConfigJson("invalid_alarm_item"));
        return;
      }
      int hour = obj["hour"].as<int>();
      int minute = obj["minute"].as<int>();
      int mask = obj["daysMask"].as<int>();
      if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || mask < 0 || mask > 127) {
        server_.send(400, "application/json; charset=utf-8", buildAlarmConfigJson("invalid_alarm_range"));
        return;
      }
      next.alarms[i].enabled = obj["enabled"].as<bool>();
      next.alarms[i].hour = static_cast<uint8_t>(hour);
      next.alarms[i].minute = static_cast<uint8_t>(minute);
      next.alarms[i].daysMask = static_cast<uint8_t>(mask);
    }
  }
  String err;
  if (!alarmService_.updateConfig(next, err)) {
    server_.send(500, "application/json; charset=utf-8", buildAlarmConfigJson(err.c_str()));
    return;
  }
  sendAlarmConfig();
}

void ClockWebServer::sendSystemInfo() {
  StaticJsonDocument<2048> doc;
  doc["firmwareVersion"] = CLOCK_V2_VERSION;
  doc["buildTime"] = __DATE__ " " __TIME__;
  doc["chipModel"] = ESP.getChipModel();
  doc["uptimeSeconds"] = uint32_t(millis() / 1000UL);
  const int load = cpuLoadPercent();
  if (load >= 0) doc["cpuLoadPct"] = load;
  else doc["cpuLoadPct"] = nullptr;
  doc["cpuMHz"] = ESP.getCpuFreqMHz();
  doc["heapBytes"] = ESP.getHeapSize();
  doc["freeHeapBytes"] = ESP.getFreeHeap();
  doc["freeMaxAllocBytes"] = ESP.getMaxAllocHeap();
  const bool connected = network_.isConnected();
  doc["wifiConnected"] = connected;
  if (connected) doc["wifiRssi"] = WiFi.RSSI();
  else doc["wifiRssi"] = nullptr;
  doc["ipAddress"] = connected ? WiFi.localIP().toString() : WiFi.softAPIP().toString();

  JsonObject storage = doc.createNestedObject("storage");
  storage["plan"] = "Plan B 16MB (2x4MB App + 7.94MB LittleFS)";
  storage["flashBytes"] = ESP.getFlashChipSize();
  storage["littlefsReady"] = hardware_.littleFs().ready;
  storage["littlefsTotalBytes"] = hardware_.littleFs().totalBytes;
  storage["littlefsUsedBytes"] = hardware_.littleFs().usedBytes;

  JsonObject display = doc.createNestedObject("display");
  display["ready"] = hardware_.display().ready();
  display["driver"] = "ILI9486 8-bit Parallel (Factory Init)";
  display["width"] = hardware_.display().width();
  display["height"] = hardware_.display().height();
  display["rotation"] = hardware_.display().rotation();
  display["backlightDuty"] = hardware_.display().brightness();
  display["backlightMaxDuty"] = CLOCK_BACKLIGHT_MAX_DUTY;

  const TfCardDiagnostic& tfDiag = tfCard.diagnostic();
  JsonObject tf = doc.createNestedObject("tfCard");
  tf["cardReady"] = tfDiag.cardReady;
  tf["mounted"] = tfDiag.mounted;
  tf["stage"] = tfDiag.stage;
  tf["error"] = tfCard.errorSummary();
  tf["sectorCount"] = tfDiag.sectorCount;
  char r7Buf[16];
  snprintf(r7Buf, sizeof(r7Buf), "0x%08lX", static_cast<unsigned long>(tfDiag.cmd8R7));
  tf["rawR7Hex"] = r7Buf;
  tf["hasCsd"] = tfDiag.hasCsd;
  tf["csdHex"] = tfCard.csdHexText();
  tf["capacityMb"] = tfCard.capacityMb();
  tf["readOnly"] = tfDiag.readOnly;
  storage::HistoryStatus hs = history_.status();
  tf["writeEnabled"] = hs.writeEnabled;
  tf["lastProbeOk"] = hs.probeOk;
  tf["writeFaulted"] = tfDiag.writeFaulted;
  char c59Buf[8];
  snprintf(c59Buf, sizeof(c59Buf), "0x%02X", tfDiag.cmd59R1);
  tf["cmd59R1Hex"] = c59Buf;
  char s0Buf[8];
  snprintf(s0Buf, sizeof(s0Buf), "0x%04X", tfDiag.sector0Sig);
  tf["sector0SigHex"] = s0Buf;
  tf["rootFileCount"] = tfDiag.rootFileCount;
  tf["rootFilesSample"] = tfDiag.rootFilesSample;

  const SensorDriver& sensor = hardware_.sensor();
  const SensorReading& reading = sensor.reading();
  JsonObject sensorObj = doc.createNestedObject("sensor");
  sensorObj["detected"] = sensor.detected();
  sensorObj["model"] = sensor.modelName();
  char addrBuf[8];
  snprintf(addrBuf, sizeof(addrBuf), "0x%02X", sensor.address());
  sensorObj["i2cAddressHex"] = sensor.address() ? addrBuf : "--";
  sensorObj["dhtPin"] = CLOCK_DHT_PIN;
  sensorObj["dhtType"] = sensor.dhtType();
  sensorObj["dhtStatus"] = sensor.dhtStatus();
  JsonArray scanned = sensorObj.createNestedArray("scannedAddresses");
  for (uint8_t i = 0; i < sensor.scannedCount(); ++i) {
    char hexAddr[8];
    snprintf(hexAddr, sizeof(hexAddr), "0x%02X", sensor.scannedAddress(i));
    scanned.add(hexAddr);
  }
  if (reading.hasTemperature) sensorObj["temperatureC"] = reading.displayTemperature();
  else sensorObj["temperatureC"] = nullptr;
  if (reading.humidityValid()) sensorObj["humidityPct"] = roundf(reading.humidityPct);
  else sensorObj["humidityPct"] = nullptr;
  if (reading.hasPressure) sensorObj["pressureKpa"] = reading.pressureKpa;
  else sensorObj["pressureKpa"] = nullptr;

  BuzzerStatus bs = hardware_.buzzer().status();
  JsonObject buzzerObj = doc.createNestedObject("buzzer");
  buzzerObj["enabled"] = bs.enabled;
  buzzerObj["active"] = bs.active;
  buzzerObj["pin"] = bs.pin;
  buzzerObj["channel"] = bs.channel;
  buzzerObj["defaultFreqHz"] = CLOCK_BUZZER_FREQ_HZ;
  buzzerObj["pattern"] = buzzer::patternName(bs.pattern);
  // 文件名和扫描结果长度不定；不能把截断的状态当成有效采样。
  if (doc.overflowed()) {
    server_.send(500, "application/json", "{\"error\":\"system_info_overflow\"}");
    return;
  }

  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json; charset=utf-8", body);
}

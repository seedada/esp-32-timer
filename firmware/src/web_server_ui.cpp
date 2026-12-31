/**
 * 功能：承载外观配置与真机试看 HTTP 接口实现，避免 web_server.cpp 超过 1000 行。
 * 用法：由 ClockWebServer::begin() 注册 /api/ui/config 与 /api/ui/preview 路由后回调。
 */
#include "web_server.h"
#include "ui/ui_schedule.h"
#include <ArduinoJson.h>

namespace {
/** 严格读取 0..1439 整数分钟，拒绝字符串、布尔、小数及越界数值。 */
bool readStrictMinute(JsonVariantConst value, uint16_t& out) {
  if (value.is<bool>() || !value.is<int>()) {
    return false;
  }
  const int raw = value.as<int>();
  if (raw < 0 || raw > static_cast<int>(ui::kMaxMinuteOfDay)) {
    return false;
  }
  out = static_cast<uint16_t>(raw);
  return true;
}
}  // namespace

bool ClockWebServer::buildUiStateJson(String& out) const {
  StaticJsonDocument<JSON_OBJECT_SIZE(2) + JSON_OBJECT_SIZE(12) + JSON_OBJECT_SIZE(7)> doc;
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
  cfgObj["screenOffEnabled"] = cfg.screenOffEnabled;
  cfgObj["screenOffStartMinutes"] = cfg.screenOffStartMinutes;
  cfgObj["screenOffEndMinutes"] = cfg.screenOffEndMinutes;

  JsonObject rtObj = doc.createNestedObject("runtime");
  rtObj["resolvedTheme"] = ui::themeKindToString(rt.resolvedTheme);
  rtObj["timeSynced"] = rt.timeSynced;
  rtObj["currentMinutes"] = rt.currentMinutes;
  rtObj["appliedBrightness"] = rt.appliedBrightness;
  rtObj["previewActive"] = rt.previewActive;
  rtObj["previewRemainingSeconds"] = rt.previewRemainingSeconds;
  rtObj["screenOff"] = rt.screenOff;

  if (doc.overflowed()) {
    return false;
  }
  out.clear();
  serializeJson(doc, out);
  return true;
}

void ClockWebServer::sendUiConfig() {
  String body;
  if (!buildUiStateJson(body)) {
    server_.send(500, "application/json; charset=utf-8", "{\"error\":\"ui_state_overflow\"}");
    return;
  }
  server_.send(200, "application/json; charset=utf-8", body);
}

void ClockWebServer::handleUpdateUiConfig() {
  if (!server_.hasArg("plain")) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"missing_body\"}");
    return;
  }
  StaticJsonDocument<768> doc;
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

  // 旧客户端省略息屏字段时保留设备已有值；传入字段则严格校验类型、范围与非同刻。
  if (doc.containsKey("screenOffEnabled")) {
    if (!doc["screenOffEnabled"].is<bool>()) {
      server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_screen_off_schedule\"}");
      return;
    }
    next.screenOffEnabled = doc["screenOffEnabled"].as<bool>();
  }
  if (doc.containsKey("screenOffStartMinutes")) {
    if (!readStrictMinute(doc["screenOffStartMinutes"], next.screenOffStartMinutes)) {
      server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_screen_off_schedule\"}");
      return;
    }
  }
  if (doc.containsKey("screenOffEndMinutes")) {
    if (!readStrictMinute(doc["screenOffEndMinutes"], next.screenOffEndMinutes)) {
      server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_screen_off_schedule\"}");
      return;
    }
  }
  if (!ui::isScreenOffScheduleValid(
          next.screenOffEnabled, next.screenOffStartMinutes, next.screenOffEndMinutes)) {
    server_.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_screen_off_schedule\"}");
    return;
  }

  if (!uiManager_.updateConfig(next)) {
    server_.send(500, "application/json; charset=utf-8", "{\"error\":\"ui_save_failed\"}");
    return;
  }
  sendUiConfig();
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
      sendUiConfig();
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
  sendUiConfig();
}

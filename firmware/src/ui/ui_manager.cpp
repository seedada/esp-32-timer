#include "ui/ui_manager.h"
#include "ui/ui_schedule.h"
#include <Arduino.h>
#include <WiFi.h>
#include <stdio.h>
#include <time.h>

namespace ui {

namespace {
constexpr uint32_t kMinRefreshIntervalMs = 1000UL;
constexpr uint16_t kMaxPreviewDurationSec = 60U;
}  // namespace

void UiManager::begin(HardwareManager& hardware,
                      net::NetworkManager& network,
                      net::WeatherService& weather) {
  hardware_ = &hardware;
  network_ = &network;
  weather_ = &weather;
  store_.load(config_);
  renderer_.begin(hardware.display());
  lastTickMs_ = 0;
  tick(true);
}

bool UiManager::currentTimeInfo(uint16_t& minutesOut,
                                uint8_t& hourOut,
                                uint8_t& minOut,
                                uint8_t& secOut,
                                uint16_t& yearOut,
                                uint8_t& monthOut,
                                uint8_t& dayOut,
                                uint8_t& weekdayOut) const {
  time_t now = time(nullptr);
  if (now < 1704067200L) {
    minutesOut = 0;
    hourOut = 0;
    minOut = 0;
    secOut = 0;
    yearOut = 0;
    monthOut = 0;
    dayOut = 0;
    weekdayOut = 0;
    return false;
  }
  struct tm info;
  localtime_r(&now, &info);
  hourOut = static_cast<uint8_t>(info.tm_hour);
  minOut = static_cast<uint8_t>(info.tm_min);
  secOut = static_cast<uint8_t>(info.tm_sec);
  yearOut = static_cast<uint16_t>(info.tm_year + 1900);
  monthOut = static_cast<uint8_t>(info.tm_mon + 1);
  dayOut = static_cast<uint8_t>(info.tm_mday);
  weekdayOut = static_cast<uint8_t>(info.tm_wday);
  minutesOut = static_cast<uint16_t>(info.tm_hour * 60 + info.tm_min);
  return true;
}

bool UiManager::isPreviewActive(uint32_t nowMs, uint16_t& remainingSecOut) const {
  if (!previewActive_) {
    remainingSecOut = 0;
    return false;
  }
  int32_t diff = static_cast<int32_t>(previewExpireMs_ - nowMs);
  if (diff <= 0) {
    remainingSecOut = 0;
    return false;
  }
  remainingSecOut = static_cast<uint16_t>((diff + 999) / 1000);
  return true;
}

UiRuntimeState UiManager::runtime() const {
  UiRuntimeState state;
  uint16_t minutes = 0;
  uint8_t h = 0, m = 0, s = 0, mo = 0, d = 0, wd = 0;
  uint16_t y = 0;
  state.timeSynced = currentTimeInfo(minutes, h, m, s, y, mo, d, wd);
  state.currentMinutes = minutes;
  state.previewActive = isPreviewActive(millis(), state.previewRemainingSeconds);
  state.resolvedTheme = resolveEffectiveTheme(
      config_, state.timeSynced, state.currentMinutes, state.previewActive, previewTheme_);
  state.screenOff = isScreenOffActive(
      config_, state.timeSynced, state.currentMinutes, state.previewActive);
  state.appliedBrightness = resolveAppliedBrightness(
      config_,
      state.resolvedTheme,
      state.previewActive,
      previewHasBrightness_,
      previewBrightness_,
      state.screenOff);
  return state;
}

ClockViewModel UiManager::buildViewModel() const {
  ClockViewModel vm;
  uint16_t minutes = 0;
  vm.timeSynced = currentTimeInfo(
      minutes, vm.hour, vm.minute, vm.second, vm.year, vm.month, vm.day, vm.weekday);
  vm.uptimeSeconds = millis() / 1000UL;
  vm.showSeconds = config_.showSeconds;
  vm.use24Hour = config_.use24Hour;

  if (network_) {
    net::NetworkStatus ns = network_->status();
    vm.wifiConnected = ns.connected;
    vm.apMode = ns.apActive;
    vm.showQrOverlay = ns.showingQr;
    strlcpy(vm.apSsid, ns.apSsid, sizeof(vm.apSsid));
    strlcpy(vm.apIp, ns.apIp, sizeof(vm.apIp));
    strlcpy(vm.qrPayload, ns.qrPayload, sizeof(vm.qrPayload));
    // 顶部栏展示局域网 IP（待配网时回退热点地址），方便用户直接访问后台并核对天气归属
    strlcpy(vm.ipText, ns.connected && ns.ip[0] ? ns.ip : ns.apIp, sizeof(vm.ipText));
  }

  if (weather_) {
    net::WeatherState ws = weather_->state();
    if (ws.valid) {
      vm.weatherValid = true;
      vm.weatherIcon = ws.icon;
      vm.outdoorTempC = static_cast<int16_t>(ws.tempC >= 0 ? ws.tempC + 0.5f : ws.tempC - 0.5f);
      strlcpy(vm.weatherText, ws.description, sizeof(vm.weatherText));
      if (ws.hasHumidity && ws.windText[0]) {
        snprintf(vm.weatherSubText, sizeof(vm.weatherSubText), "%.0f%% · %s", ws.humidityPct, ws.windText);
      } else if (ws.hasHumidity) {
        snprintf(vm.weatherSubText, sizeof(vm.weatherSubText), "室外湿度 %.0f%%", ws.humidityPct);
      } else if (ws.windText[0]) {
        strlcpy(vm.weatherSubText, ws.windText, sizeof(vm.weatherSubText));
      } else {
        vm.weatherSubText[0] = '\0';
      }
      for (int i = 0; i < 3; ++i) {
        vm.forecast[i].valid = ws.forecast[i].valid;
        strlcpy(vm.forecast[i].dayLabel, ws.forecast[i].dayLabel, sizeof(vm.forecast[i].dayLabel));
        vm.forecast[i].icon = ws.forecast[i].icon;
        vm.forecast[i].lowC = ws.forecast[i].lowC;
        vm.forecast[i].highC = ws.forecast[i].highC;
      }
    } else if (ws.lastError[0]) {
      strlcpy(vm.weatherText, "等待天气", sizeof(vm.weatherText));
      strlcpy(vm.weatherSubText, vm.wifiConnected ? "正在同步中" : "离线待联网", sizeof(vm.weatherSubText));
    }

    if (ws.cityName[0] && vm.wifiConnected) {
      snprintf(vm.locationText, sizeof(vm.locationText), "%s · 天气时钟", ws.cityName);
    } else if (vm.wifiConnected) {
      strlcpy(vm.locationText, "已联网 · 天气时钟", sizeof(vm.locationText));
    } else {
      strlcpy(vm.locationText, "待配网 · 天气时钟", sizeof(vm.locationText));
    }
  }

  const TfCardDiagnostic& tf = tfCard.diagnostic();
  vm.tfMounted = tf.mounted;
  vm.tfReadOnly = tf.readOnly;

  if (hardware_) {
    const SensorDriver& sensor = hardware_->sensor();
    const SensorReading& r = sensor.reading();
    vm.sensorModel = sensor.detected() ? sensor.modelName() : "";
    vm.hasIndoorHumidity = r.humidityValid();
    vm.hasIndoorPressure = r.hasPressure;
    vm.hasIndoorTemp = r.hasTemperature;
    vm.sensorValid = sensor.detected() && (r.hasTemperature || r.hasPressure || vm.hasIndoorHumidity);
    if (r.hasTemperature) vm.indoorTempC = r.displayTemperature();
    if (vm.hasIndoorHumidity) vm.indoorHumidityPct = lroundf(r.humidityPct);
    if (r.hasPressure) vm.indoorPressureKpa = roundf(r.pressureKpa * 10.0f) / 10.0f;
  }
  return vm;
}

void UiManager::tick(bool forceRedraw) {
  if (!hardware_) {
    return;
  }
  uint32_t nowMs = millis();
  if (previewActive_ && static_cast<int32_t>(previewExpireMs_ - nowMs) <= 0) {
    previewActive_ = false;
    previewHasBrightness_ = false;
    forceRedraw = true;
  }
  if (!forceRedraw && lastTickMs_ != 0 && (nowMs - lastTickMs_) < kMinRefreshIntervalMs) {
    return;
  }
  lastTickMs_ = nowMs;

  UiRuntimeState rt = runtime();
  if (hardware_->display().brightness() != rt.appliedBrightness) {
    hardware_->display().setBrightness(rt.appliedBrightness);
  }
  ClockViewModel vm = buildViewModel();
  renderer_.render(vm, rt.resolvedTheme, forceRedraw);
}

bool UiManager::updateConfig(const UiConfig& next) {
  UiConfig sanitized = next;
  sanitizeUiConfig(sanitized);
  // NVS 持久化失败时不能改动内存配置或结束试看，保持设备状态与存储一致。
  if (!store_.save(sanitized)) {
    return false;
  }
  config_ = sanitized;
  previewActive_ = false;
  previewHasBrightness_ = false;
  tick(true);
  return true;
}

void UiManager::setPreview(bool hasTheme,
                           ThemeKind theme,
                           bool hasBrightness,
                           uint16_t brightness,
                           uint16_t durationSeconds) {
  uint16_t clampedSec = durationSeconds == 0 ? 30U : durationSeconds;
  if (clampedSec > kMaxPreviewDurationSec) clampedSec = kMaxPreviewDurationSec;
  previewActive_ = true;
  previewTheme_ = hasTheme ? theme : runtime().resolvedTheme;
  previewHasBrightness_ = hasBrightness;
  previewBrightness_ = brightness;
  previewExpireMs_ = millis() + static_cast<uint32_t>(clampedSec) * 1000UL;
  tick(true);
}

void UiManager::clearPreview() {
  if (!previewActive_) return;
  previewActive_ = false;
  previewHasBrightness_ = false;
  tick(true);
}

}  // namespace ui

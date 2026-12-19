#pragma once
#include "hardware/hardware_manager.h"
#include "net/network_manager.h"
#include "net/weather_service.h"
#include "ui/clock_renderer.h"
#include "ui/ui_config_store.h"
#include "ui/ui_types.h"

namespace ui {

/**
 * 功能：统一编排外观配置、定时浅/深切换、临时预览覆盖、扫码配网画面与真实天气视图组装。
 * 用法：UiManager uiManager; uiManager.begin(hardware, network, weather); uiManager.tick();
 */
class UiManager {
 public:
  void begin(HardwareManager& hardware, net::NetworkManager& network, net::WeatherService& weather);
  void tick(bool forceRedraw = false);

  const UiConfig& config() const { return config_; }
  UiRuntimeState runtime() const;

  bool updateConfig(const UiConfig& next);
  void setPreview(bool hasTheme,
                  ThemeKind theme,
                  bool hasBrightness,
                  uint16_t brightness,
                  uint16_t durationSeconds);
  void clearPreview();

 private:
  ClockViewModel buildViewModel() const;
  bool currentTimeInfo(uint16_t& minutesOut,
                       uint8_t& hourOut,
                       uint8_t& minOut,
                       uint8_t& secOut,
                       uint16_t& yearOut,
                       uint8_t& monthOut,
                       uint8_t& dayOut,
                       uint8_t& weekdayOut) const;
  bool isPreviewActive(uint32_t nowMs, uint16_t& remainingSecOut) const;

  HardwareManager* hardware_ = nullptr;
  net::NetworkManager* network_ = nullptr;
  net::WeatherService* weather_ = nullptr;
  UiConfigStore store_;
  ClockRenderer renderer_;
  UiConfig config_;

  bool previewActive_ = false;
  ThemeKind previewTheme_ = ThemeKind::Dark;
  bool previewHasBrightness_ = false;
  uint16_t previewBrightness_ = kDefaultDayBrightness;
  uint32_t previewExpireMs_ = 0;
  uint32_t lastTickMs_ = 0;
};

}  // namespace ui

#pragma once
#include <WebServer.h>
extern "C" void clockBoundedParser();
#ifdef CLOCK_LATENCY
#include "http_receive.h"
class DiagnosticServer : public WebServer {
 public:
  using WebServer::WebServer;
  void handleClient();
 private:
  clock_http::ClientSpan span_{};
};
#endif
#include "alarm/alarm_service.h"
#include "hardware/hardware_manager.h"
#include "net/network_manager.h"
#include "net/weather_service.h"
#include "ota/ota_service.h"
#include "storage/history_service.h"
#include "ui/ui_manager.h"

/**
 * 功能：提供管理后台 HTTP 服务，输出内嵌 Gzip 网页、诊断、外观、配网扫码、天气、历史与 OTA 接口。
 */
class ClockWebServer {
 public:
  ClockWebServer(HardwareManager& hardware,
                 clock_alarm::AlarmService& alarmService,
                 net::NetworkManager& network,
                 net::WeatherService& weather,
                 storage::HistoryService& history,
                 ota::OtaService& ota,
                 ui::UiManager& uiManager,
                 uint16_t port = 80);
  void begin();
  void tick();

 private:
  void sendSystemInfo();
  void sendUiConfig();
  void handleUpdateUiConfig();
  void handleUiPreview();

  void sendNetworkStatus();
  void handleNetworkScan();
  void handleSaveWifi();
  void handlePortalQr();

  void sendWeatherConfig();
  void handleUpdateWeatherConfig();
  void handleWeatherRefresh();
  void handleUpdateCustomCa();

  void sendHistoryStatus();
  void handleUpdateHistoryConfig();
  void handleHistoryProbe();

  void sendOtaStatus();
  void handleOtaConfirm();
  void handleOtaRollback();

  void sendBuzzerStatus();
  void handleBuzzerTest();
  void handleBuzzerStop();

  void sendAlarmConfig();
  void handleUpdateAlarmConfig();

  void sendEmbeddedAsset(const char* route);
  bool buildUiStateJson(String& out) const;
  String buildWeatherStateJson() const;
  String buildHistoryStatusJson(const char* extraError = nullptr) const;
  String buildOtaStatusJson(const char* extraError = nullptr) const;
  String buildBuzzerStatusJson(const char* extraError = nullptr) const;
  String buildAlarmConfigJson(const char* extraError = nullptr) const;

  HardwareManager& hardware_;
  clock_alarm::AlarmService& alarmService_;
  net::NetworkManager& network_;
  net::WeatherService& weather_;
  storage::HistoryService& history_;
  ota::OtaService& ota_;
  ui::UiManager& uiManager_;
#ifdef CLOCK_LATENCY
  DiagnosticServer server_;
#else
  WebServer server_;
#endif
  bool started_ = false;
};

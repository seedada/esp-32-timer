#include <Arduino.h>
#include "latency.h"
#include "alarm/alarm_service.h"
#include "hardware/hardware_manager.h"
#include "net/network_manager.h"
#include "net/weather_service.h"
#include "ota/ota_service.h"
#include "storage/history_service.h"
#include "ui/ui_manager.h"
#include "web_assets.h"
#include "web_server.h"

namespace {
HardwareManager hardware;
clock_alarm::AlarmService alarmService;
net::NetworkManager network;
net::WeatherService weatherService;
storage::HistoryService historyService;
ota::OtaService otaService;
ui::UiManager uiManager;
ClockWebServer webServer(hardware, alarmService, network, weatherService, historyService, otaService, uiManager, 80);
}  // namespace

/**
 * 功能：固件入口，启动硬件、配网、NTP、多源天气、受控历史、双分区 OTA 及管理后台。
 */
void setup() {
  Serial.begin(115200);
  Serial.printf("[BOOT] Weather Clock v2 %s (web files=%u, gzip=%u bytes)\n",
                CLOCK_V2_VERSION,
                static_cast<unsigned>(webAssetCount()),
                static_cast<unsigned>(webAssetTotalGzipBytes()));

  hardware.begin();
  alarmService.begin(hardware);
  network.begin();
  weatherService.begin(network);
  historyService.begin(hardware, weatherService);
  otaService.begin(hardware, weatherService);
  uiManager.begin(hardware, network, weatherService);
  webServer.begin();
  Serial.println("[NET] HTTP server started on port 80");
}

/**
 * 功能：主循环驱动外设与网络；OTA 上传/重启期间暂停天气与 TF 写入避免争抢 Flash 与堆内存。
 */
void loop() {
  CLOCK_TIME(Loop);
  hardware.tick(otaService.isBusy());
  network.tick();
  otaService.tick();
  // 先接收排队请求，再判断是否允许采样：例如本次请求可能刚刚开启 OTA。
  webServer.tick();
  if (!otaService.isBusy()) {
    alarmService.tick();
    weatherService.tick();
    historyService.tick();
  }
  webServer.tick();
  uiManager.tick();
  delay(1);
}

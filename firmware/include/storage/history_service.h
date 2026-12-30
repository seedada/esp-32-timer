#pragma once
#include <Arduino.h>
#include <WebServer.h>
#include "hardware/hardware_manager.h"
#include "net/weather_service.h"
#include "storage/history_logic.h"

namespace storage {
// 设置页和系统诊断读取副本，不在轮询时打开 TF 文件。
struct HistoryStatus {
  bool writeEnabled = false;
  uint32_t intervalSec = kHistoryDefaultIntervalSec;
  bool probeOk = false;
  uint32_t probeEpoch = 0;
  char probeMsg[48] = {};
  bool writeFaulted = false;
  char lastWriteError[64] = {};
  uint32_t lastWriteEpoch = 0;
  uint32_t ramCount = 0;
  bool tfMounted = false;
  bool tfReadOnly = true;
  char currentLogPath[32] = {};
  uint32_t currentLogBytes = 0;
  uint32_t maxFileBytes = kHistoryMaxFileBytes;
};

/** 主循环独占采样和查询，避免在卡锁内等待 HTTP。
 * 例：history.begin(hardware, weather) 后在非 OTA 轮次调用 history.tick()。 */
class HistoryService {
 public:
  void begin(HardwareManager& hardware, net::WeatherService& weather);
  void tick();
  HistoryStatus status() const;
  bool updateConfig(bool hasWriteEnabled, bool writeEnabled, bool hasInterval,
                    uint32_t intervalSec, String& errorOut);
  bool runProbe(String& errorOut);
  void sendRange(WebServer& server);
 private:
  void loadConfig();
  void persistConfig() const;
  void refreshCurrentLogMeta();
  bool appendSampleToTf(HistorySample& sample);
  static void formatDailyPath(uint32_t day, char* out, size_t capacity);

  HardwareManager* hardware_ = nullptr;
  net::WeatherService* weather_ = nullptr;
  HistoryRing ring_;
  HistoryStatus state_;
  uint32_t boot_ = 0, structure_ = 0, lastSampleMs_ = 0;
  char month_[24] = {};
  uint32_t monthMount_ = 0;
};
}  // namespace storage

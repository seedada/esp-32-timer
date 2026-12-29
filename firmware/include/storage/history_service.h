#pragma once
#include <Arduino.h>
#include <WebServer.h>
#include "hardware/hardware_manager.h"
#include "net/weather_service.h"
#include "storage/history_logic.h"

namespace storage {

/**
 * 功能：汇总历史记录与 TF 受控写入门的运行状态，供 GET /api/history/status 返回。
 */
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

/**
 * 功能：管理内存 144 条历史环形缓冲、TF 卡受控追加（仅 /clock_v2/）、
 *       旧 CSV 只读浏览/尾窗口预览与流式下载。
 * 原因：所有写卡路径硬编码于本类，保证根目录旧文件（含 2025v.csv）零误改。
 */
class HistoryService {
 public:
  void begin(HardwareManager& hardware, net::WeatherService& weather);
  void tick();

  HistoryStatus status() const;
  bool updateConfig(bool hasWriteEnabled,
                    bool writeEnabled,
                    bool hasInterval,
                    uint32_t intervalSec,
                    String& errorOut);
  bool runProbe(String& errorOut);

  void sendRamJson(WebServer& server) const;
  void sendFilesJson(WebServer& server) const;
  void sendCsvPreview(WebServer& server,
                      const String& rawPath,
                      const String& beginDate,
                      const String& endDate) const;
  void sendCsvChunk(WebServer& server, const String& rawPath, const String& rawOffset) const;
  void sendCsvDownload(WebServer& server, const String& rawPath) const;

 private:
  void loadConfig();
  void persistConfig() const;
  void refreshCurrentLogMeta();
  bool appendSampleToTf(const HistorySample& sample, const char* weatherDesc);
  void formatDailyPath(uint32_t epoch, char* out, size_t outCap) const;

  HardwareManager* hardware_ = nullptr;
  net::WeatherService* weather_ = nullptr;
  HistoryRingBuffer<kHistoryRamCapacity> ring_;

  bool writeEnabled_ = false;
  uint32_t intervalSec_ = kHistoryDefaultIntervalSec;
  bool probeOk_ = false;
  uint32_t probeEpoch_ = 0;
  char probeMsg_[48] = {};
  char lastWriteError_[64] = {};
  uint32_t lastWriteEpoch_ = 0;
  char currentLogPath_[32] = {};
  uint32_t currentLogBytes_ = 0;
  uint32_t lastSampleMs_ = 0;
  bool hasSampled_ = false;
};

}  // namespace storage

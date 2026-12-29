#pragma once
#include <Arduino.h>
#include <WebServer.h>
#include "hardware/hardware_manager.h"
#include "net/weather_service.h"
#include "ota/ota_logic.h"

namespace ota {

/**
 * 功能：汇总双分区 OTA 运行态、试运行自动确认倒计时与备用槽位回滚信息。
 */
struct OtaStatus {
  char runningPartition[16] = {};
  char targetPartition[16] = {};
  uint32_t targetSlotBytes = 0;
  bool canRollBack = false;
  char rollbackVersion[32] = {};
  bool pendingVerify = false;
  uint32_t confirmRemainingSec = 0;
  bool busy = false;
  bool rebooting = false;
  uint32_t writtenBytes = 0;
  uint32_t expectedBytes = 0;
  char lastError[96] = {};
};

/**
 * 功能：提供单文件 firmware.bin 流式 OTA 写入、15 秒试运行自动确认及双槽位手动回滚。
 * 原因：无 PSRAM 的 ESP32 绝不能把完整镜像缓存在 RAM，必须在上传回调内逐块落盘并校验 MD5。
 */
class OtaService {
 public:
  void begin(HardwareManager& hardware, net::WeatherService& weather);
  void tick();

  bool isBusy() const { return busy_ || rebootPending_; }
  OtaStatus status() const;

  bool confirmCurrentApp(String& errorOut);
  bool triggerRollback(String& errorOut);

  void start(WebServer& server);
  void resume(WebServer& server);
  void receiveChunk(WebServer& server);
  void commitChunk(WebServer& server);
  void finish(WebServer& server);
  // WebServer 单次 handleClient 同步解析一个请求，返回后不得复用上一请求的文件内容。
  void clearRequest() { received_ = 0; part_ = Part::Empty; }

 private:
  void refreshPartitionMeta();
  void failUpload(const char* msg);

  HardwareManager* hardware_ = nullptr;
  net::WeatherService* weather_ = nullptr;

  char runningLabel_[16] = {};
  char targetLabel_[16] = {};
  uint32_t targetSlotBytes_ = kMaxFirmwareBytes;
  bool canRollBack_ = false;
  char rollbackVersion_[32] = {};

  bool pendingVerify_ = false;
  uint32_t bootMs_ = 0;

  bool busy_ = false;
  enum class Part { Empty, Receiving, Complete, Invalid };
  Part part_ = Part::Empty;
  uint8_t* chunk_ = nullptr;
  size_t received_ = 0;
  uint32_t lastActivity_ = 0;
  char session_[17] = {};
  bool matches(WebServer& server) const;
  void reply(WebServer& server, int code = 200, const char* error = nullptr);
  uint32_t expectedBytes_ = 0;
  uint32_t writtenBytes_ = 0;
  char expectedMd5_[33] = {};
  char lastError_[96] = {};

  bool rebootPending_ = false;
  bool rollbackInvalidOnReboot_ = false;
  uint32_t rebootAtMs_ = 0;
};

}  // namespace ota

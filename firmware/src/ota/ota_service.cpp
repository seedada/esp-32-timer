#include "ota/ota_service.h"
#include <ArduinoJson.h>
#include <Update.h>
#include <esp_ota_ops.h>

namespace ota {

void OtaService::begin(HardwareManager& hardware, net::WeatherService& weather) {
  hardware_ = &hardware;
  weather_ = &weather;
  bootMs_ = millis();
  refreshPartitionMeta();

  const esp_partition_t* running = esp_ota_get_running_partition();
  if (running) {
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
      pendingVerify_ = true;
      Serial.println("[OTA] Running image is PENDING_VERIFY; auto-confirm in 15s after healthy boot");
    }
  }
}

void OtaService::refreshPartitionMeta() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);

  strlcpy(runningLabel_, running ? running->label : "unknown", sizeof(runningLabel_));
  strlcpy(targetLabel_, next ? next->label : "unknown", sizeof(targetLabel_));
  targetSlotBytes_ = next ? static_cast<uint32_t>(next->size) : kMaxFirmwareBytes;
  canRollBack_ = false;
  rollbackVersion_[0] = '\0';

  if (next && Update.canRollBack()) {
    canRollBack_ = true;
    esp_app_desc_t desc{};
    if (esp_ota_get_partition_description(next, &desc) == ESP_OK && desc.version[0] != '\0') {
      strlcpy(rollbackVersion_, desc.version, sizeof(rollbackVersion_));
    } else {
      strlcpy(rollbackVersion_, "旧版本", sizeof(rollbackVersion_));
    }
  }
}

void OtaService::tick() {
  if (busy_ && sessionExpired(millis(), lastActivity_)) {
    failUpload("上传已超时，请重新选择固件");
  }
  if (rebootPending_ && static_cast<int32_t>(millis() - rebootAtMs_) >= 0) {
    delay(50);
    if (rollbackInvalidOnReboot_) {
      Serial.println("[OTA] Marking pending image invalid and rolling back...");
      if (esp_ota_mark_app_invalid_rollback_and_reboot() == ESP_OK) {
        return;
      }
      // 若 IDF 原生回滚失败，退回常规备用槽位切换再重启
      Update.rollBack();
    }
    Serial.println("[OTA] Rebooting into selected partition...");
    ESP.restart();
    return;
  }

  // 新固件稳定运行 15 秒且屏幕就绪后自动确认，消除每次升级还要手动点确认的负担
  if (pendingVerify_ && !busy_ && hardware_ && hardware_->display().ready()) {
    uint32_t elapsed = static_cast<uint32_t>(millis() - bootMs_);
    if (elapsed >= kAutoConfirmDelayMs) {
      String err;
      if (confirmCurrentApp(err)) {
        Serial.println("[OTA] Auto-confirmed running image");
      }
    }
  }
}

OtaStatus OtaService::status() const {
  OtaStatus s;
  strlcpy(s.runningPartition, runningLabel_, sizeof(s.runningPartition));
  strlcpy(s.targetPartition, targetLabel_, sizeof(s.targetPartition));
  s.targetSlotBytes = targetSlotBytes_;
  s.canRollBack = canRollBack_;
  strlcpy(s.rollbackVersion, rollbackVersion_, sizeof(s.rollbackVersion));
  s.pendingVerify = pendingVerify_;
  if (pendingVerify_) {
    uint32_t elapsed = static_cast<uint32_t>(millis() - bootMs_);
    s.confirmRemainingSec = elapsed >= kAutoConfirmDelayMs ? 0 : (kAutoConfirmDelayMs - elapsed + 999) / 1000;
  }
  s.busy = busy_;
  s.rebooting = rebootPending_;
  s.writtenBytes = writtenBytes_;
  s.expectedBytes = expectedBytes_;
  strlcpy(s.lastError, lastError_, sizeof(s.lastError));
  return s;
}

bool OtaService::confirmCurrentApp(String& errorOut) {
  if (!pendingVerify_) {
    return true;
  }
  esp_err_t res = esp_ota_mark_app_valid_cancel_rollback();
  if (res != ESP_OK) {
    errorOut = "确认当前固件失败（错误码 " + String(static_cast<int>(res)) + "）";
    strlcpy(lastError_, errorOut.c_str(), sizeof(lastError_));
    return false;
  }
  pendingVerify_ = false;
  lastError_[0] = '\0';
  return true;
}

bool OtaService::triggerRollback(String& errorOut) {
  if (busy_ || rebootPending_) {
    errorOut = "当前正在执行升级或重启";
    return false;
  }
  if (!canRollBack_) {
    errorOut = "备用槽位没有可启动的有效旧固件";
    return false;
  }

  // 延迟 1.5s 在 tick() 中执行回滚或重启，保证浏览器先收到 HTTP 200 响应
  if (pendingVerify_) {
    rollbackInvalidOnReboot_ = true;
    lastError_[0] = '\0';
    rebootPending_ = true;
    rebootAtMs_ = millis() + kRebootDelayMs;
    return true;
  }
  if (!Update.rollBack()) {
    errorOut = "切换备用启动分区失败";
    return false;
  }
  rollbackInvalidOnReboot_ = false;
  lastError_[0] = '\0';
  rebootPending_ = true;
  rebootAtMs_ = millis() + kRebootDelayMs;
  return true;
}

/** 只在不可恢复的写入错误或会话过期时调用，例如 failUpload(Update.errorString())。
 * 普通网络断开仅丢弃尚未提交的一片，不能销毁 Update 内部缓冲和累计校验状态。
 */
void OtaService::failUpload(const char* msg) {
  strlcpy(lastError_, msg, sizeof(lastError_));
  if (Update.isRunning()) Update.abort();
  free(chunk_);
  chunk_ = nullptr;
  busy_ = false;
  session_[0] = '\0';
  refreshPartitionMeta();
  weather_->pauseForOta(false);
}

// size 和 offset 最多 7 位十进制；拒绝空串、负数和带后缀的偏移，避免把无效值当首片。
static uint32_t byteCount(const String& text) {
  if (!text.length() || text.length() > 7 || strspn(text.c_str(), "0123456789") != text.length()) return UINT32_MAX;
  return strtoul(text.c_str(), nullptr, 10);
}

bool OtaService::matches(WebServer& server) const {
  return busy_ && server.arg("session") == session_;
}

/** 返回已被 Update 接收的连续字节数，浏览器不得用发出的流量代替它。
 * 例如 reply(server, 409, "会话已过期") 不透露其他上传者的会话标识。
 */
void OtaService::reply(WebServer& server, int code, const char* error) {
  StaticJsonDocument<256> doc;
  doc["ok"] = code == 200;
  if (error) doc["error"] = error;
  else {
    // 旧固件没有此标记，新页面连接它时仍须按固定 16 KiB 发送。
    doc["adaptive"] = true;
    doc["session"] = session_;
    doc["writtenBytes"] = writtenBytes_;
    doc["rebooting"] = rebootPending_;
    doc["targetPartition"] = targetLabel_;
  }
  String body;
  serializeJson(doc, body);
  server.send(code, "application/json; charset=utf-8", body);
}

/** POST /api/ota/start?size=...&md5=...，重复选择同一镜像只取回断点。
 * 新任务必须持有天气互斥许可，直至失败、超时或成功重启，避免 TLS 争用堆内存。
 */
void OtaService::start(WebServer& server) {
  const uint32_t size = byteCount(server.arg("size"));
  char digest[33];
  const String md5 = server.arg("md5");
  if (!isValidFirmwareSize(size, targetSlotBytes_) || md5.length() != 32 || !normalizeMd5Hex(md5.c_str(), digest)) {
    return reply(server, 400, "固件大小或 MD5 无效");
  }
  if (rebootPending_ || pendingVerify_) return reply(server, 409, "请等待重启或试运行确认完成");
  if (busy_) {
    if (size != expectedBytes_ || strcmp(digest, expectedMd5_)) {
      return reply(server, 409, "另一固件正在上传，请在空闲 3 分钟后再试");
    }
    lastActivity_ = millis();
    return reply(server);
  }
  if (!weather_->pauseForOta(true)) return reply(server, 503, "正在同步天气，稍后重试");
  if (ESP.getMaxAllocHeap() < 32768UL || !(chunk_ = static_cast<uint8_t*>(malloc(kChunkBytes)))) {
    weather_->pauseForOta(false);
    return reply(server, 503, "升级缓冲内存不足");
  }
  writtenBytes_ = 0;
  expectedBytes_ = size;
  strlcpy(expectedMd5_, digest, sizeof(expectedMd5_));
  if (!Update.begin(size, U_FLASH) || !Update.setMD5(expectedMd5_)) {
    failUpload(Update.errorString());
    return reply(server, 500, lastError_);
  }
  snprintf(session_, sizeof(session_), "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
  busy_ = true;
  lastActivity_ = millis();
  lastError_[0] = '\0';
  reply(server);
}

void OtaService::resume(WebServer& server) {
  if (!matches(server)) return reply(server, 409, "会话已失效，请检查设备状态");
  lastActivity_ = millis();
  reply(server);
}

/** multipart 回调可能执行多次，只有当前请求完整结束后才允许 commitChunk 写入。
 * 例如第 8 KiB 断线时丢弃本片，重连后仍从原偏移上传，避免重复写半片。
 */
void OtaService::receiveChunk(WebServer& server) {
  // 当前 WebServer 对非表单也调用同一回调，此时只有 raw()，不能解引用 upload()。
  if (!server.header("Content-Type").startsWith("multipart/form-data;")) return;
  HTTPUpload& file = server.upload();
  if (file.status == UPLOAD_FILE_START) {
    part_ = part_ == Part::Empty && matches(server) && file.name == "firmware" ? Part::Receiving : Part::Invalid;
  } else if (file.status == UPLOAD_FILE_ABORTED) {
    part_ = Part::Invalid;
  } else if (part_ == Part::Receiving) {
    if (file.status == UPLOAD_FILE_WRITE) {
      if (file.currentSize > kChunkBytes - received_) {
        part_ = Part::Invalid;
        return;
      }
      memcpy(chunk_ + received_, file.buf, file.currentSize);
      received_ += file.currentSize;
    } else if (file.status == UPLOAD_FILE_END && file.totalSize == received_) {
      part_ = Part::Complete;
    }
  }
}

void OtaService::commitChunk(WebServer& server) {
  if (!matches(server)) return reply(server, 409, "会话已失效，请检查设备状态");
  if (part_ != Part::Complete) return reply(server, 400, "分片不完整或格式错误");
  const uint32_t offset = byteCount(server.arg("offset"));
  const auto action = chunkAction(writtenBytes_, offset, received_, expectedBytes_);
  if (action == ChunkAction::Reject) return reply(server, 409, "分片位置或长度不匹配，请重新续传");
  if (action == ChunkAction::Write) {
    const char* error = nullptr;
    if (!offset && !validateEsp32ImageHeader(chunk_, received_, error)) {
      failUpload(error);
      return reply(server, 422, lastError_);
    }
    if (Update.write(chunk_, received_) != received_ || Update.hasError()) {
      failUpload(Update.errorString());
      return reply(server, 500, lastError_);
    }
    writtenBytes_ += received_;
    canRollBack_ = false;
  }
  lastActivity_ = millis();
  reply(server);
}

/** POST /api/ota/finish?session=... 是唯一激活入口，最后一片丢应答时不会提前切槽。 */
void OtaService::finish(WebServer& server) {
  if (!matches(server)) return reply(server, 409, "会话已失效，请检查设备状态");
  if (writtenBytes_ != expectedBytes_) return reply(server, 409, "上传尚未完成");
  if (!Update.end(false)) {
    failUpload(Update.errorString());
    return reply(server, 422, lastError_);
  }
  free(chunk_);
  chunk_ = nullptr;
  busy_ = false;
  rebootPending_ = true;
  rebootAtMs_ = millis() + kRebootDelayMs;
  reply(server);
}

}  // namespace ota

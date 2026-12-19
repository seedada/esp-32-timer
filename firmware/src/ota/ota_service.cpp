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
    errorOut = String("确认当前固件失败（错误码 ") + String(static_cast<int>(res)) + "）";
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
    strlcpy(lastError_, errorOut.c_str(), sizeof(lastError_));
    return false;
  }
  rollbackInvalidOnReboot_ = false;
  lastError_[0] = '\0';
  rebootPending_ = true;
  rebootAtMs_ = millis() + kRebootDelayMs;
  return true;
}

void OtaService::failUpload(const char* msg) {
  uploadFailed_ = true;
  uploadSucceeded_ = false;
  strlcpy(lastError_, msg ? msg : "固件升级失败", sizeof(lastError_));
  if (busy_) {
    Update.abort();
  }
}

void OtaService::handleUploadChunk(WebServer& server) {
  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    uploadFailed_ = false;
    uploadSucceeded_ = false;
    headerChecked_ = false;
    headerLen_ = 0;
    writtenBytes_ = 0;
    expectedBytes_ = 0;
    expectedMd5_[0] = '\0';
    lastError_[0] = '\0';

    if (busy_ || rebootPending_) {
      failUpload("已有升级任务正在进行");
      return;
    }
    if (weather_ && weather_->state().loading) {
      failUpload("天气正在 HTTPS 同步，请 10 秒后再试");
      return;
    }
    if (ESP.getMaxAllocHeap() < 32768UL) {
      failUpload("当前堆内存偏紧，暂不执行升级");
      return;
    }

    uint32_t reqSize = static_cast<uint32_t>(strtoul(server.arg("size").c_str(), nullptr, 10));
    if (!isValidFirmwareSize(reqSize, targetSlotBytes_)) {
      failUpload("固件大小无效或超出 4 MiB 应用分区上限");
      return;
    }
    expectedBytes_ = reqSize;

    String rawMd5 = server.arg("md5");
    if (rawMd5.length() > 0 && !normalizeMd5Hex(rawMd5.c_str(), expectedMd5_)) {
      failUpload("MD5 校验值格式无效（需 32 位十六进制）");
      return;
    }

    busy_ = true;
    if (!Update.begin(expectedBytes_, U_FLASH)) {
      failUpload(Update.errorString());
      busy_ = false;
      return;
    }
    if (expectedMd5_[0] != '\0') {
      Update.setMD5(expectedMd5_);
    }
    return;
  }

  if (upload.status == UPLOAD_FILE_WRITE) {
    if (uploadFailed_ || !busy_) {
      return;
    }
    if (writtenBytes_ + upload.currentSize > expectedBytes_) {
      failUpload("上传字节数超出声明的固件大小");
      busy_ = false;
      return;
    }

    const uint8_t* data = upload.buf;
    size_t len = upload.currentSize;
    if (!headerChecked_) {
      size_t need = sizeof(headerBuf_) - headerLen_;
      size_t take = len < need ? len : need;
      memcpy(headerBuf_ + headerLen_, data, take);
      headerLen_ += take;
      if (headerLen_ < sizeof(headerBuf_)) {
        return;
      }
      const char* hdrErr = nullptr;
      if (!validateEsp32ImageHeader(headerBuf_, headerLen_, hdrErr)) {
        failUpload(hdrErr ? hdrErr : "固件头部校验失败");
        busy_ = false;
        return;
      }
      headerChecked_ = true;
      if (Update.write(headerBuf_, headerLen_) != headerLen_) {
        failUpload(Update.errorString());
        busy_ = false;
        return;
      }
      writtenBytes_ += headerLen_;
      data += take;
      len -= take;
    }

    if (len > 0) {
      if (Update.write(const_cast<uint8_t*>(data), len) != len) {
        failUpload(Update.errorString());
        busy_ = false;
        return;
      }
      writtenBytes_ += len;
    }
    yield();
    return;
  }

  if (upload.status == UPLOAD_FILE_END) {
    if (uploadFailed_ || !busy_) {
      busy_ = false;
      return;
    }
    if (!headerChecked_ || writtenBytes_ != expectedBytes_) {
      failUpload("上传不完整，已放弃写入并保持原固件");
      busy_ = false;
      return;
    }
    // 严格传 false，绝不允许未传满期望长度时激活新分区
    if (!Update.end(false)) {
      failUpload(Update.errorString());
      busy_ = false;
      return;
    }
    uploadSucceeded_ = true;
    busy_ = false;
    lastError_[0] = '\0';
    rollbackInvalidOnReboot_ = false;
    rebootPending_ = true;
    rebootAtMs_ = millis() + kRebootDelayMs;
    return;
  }

  if (upload.status == UPLOAD_FILE_ABORTED) {
    failUpload("上传连接中断，已放弃本次升级");
    busy_ = false;
  }
}

void OtaService::handleUploadComplete(WebServer& server) {
  StaticJsonDocument<256> doc;
  if (uploadSucceeded_ && !uploadFailed_) {
    doc["ok"] = true;
    doc["rebooting"] = true;
    doc["writtenBytes"] = writtenBytes_;
    doc["targetPartition"] = targetLabel_;
    String body;
    serializeJson(doc, body);
    server.send(200, "application/json; charset=utf-8", body);
    return;
  }
  doc["ok"] = false;
  doc["error"] = lastError_[0] ? lastError_ : "未收到有效固件文件";
  String body;
  serializeJson(doc, body);
  server.send(400, "application/json; charset=utf-8", body);
}

}  // namespace ota

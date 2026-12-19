#pragma once
#include <Arduino.h>
#include <DNSServer.h>
#include <atomic>
#include <stdint.h>
#include "net/wifi_profiles.h"

namespace net {

/** 功能：Wi-Fi 状态对外只读快照，绝不包含 Wi-Fi 密码原文。 */
struct NetworkStatus {
  bool configured = false;
  bool connected = false;
  bool apActive = false;
  bool showingQr = false;
  bool ntpConfigured = false;
  bool timeSynced = false;
  int32_t rssi = 0;
  char ssid[33] = "";
  bool hasPassword = false;
  char ip[20] = "0.0.0.0";
  char apSsid[32] = "";
  char apIp[20] = "192.168.4.1";
  char qrPayload[64] = "";
};

/**
 * 功能：管理无密码开放配网热点、强制门户 DNS、STA 凭据持久化与北京时间 NTP 校时。
 * 原因：使用独立 NVS 命名空间 clock_v2_net 且关闭底层 WiFi.persistent，避免覆盖原厂数据。
 */
class NetworkManager {
 public:
  void begin();
  void tick();

  bool saveCredentials(const String& ssid, const String& password, bool keepExistingPassword);
  // i 从零开始，只公开密码是否存在；例如 connectSaved(savedSsid(0)) 无需回传密码。
  uint8_t savedCount() const { return profiles_.count; }
  String savedSsid(size_t i) const { return i < savedCount() ? profiles_.entries[i].ssid : ""; }
  bool savedHasPassword(size_t i) const { return i < savedCount() && profiles_.entries[i].password[0]; }
  bool connectSaved(const String& ssid);
  bool forgetSaved(const String& ssid);
  void showQrOverlay(uint16_t durationSeconds);
  void hideQrOverlay();

  bool isShowingQr() const;
  bool isConnected() const;
  bool isApActive() const { return apActive_; }
  const char* apSsid() const { return apSsid_; }
  const char* qrPayload() const { return qrPayload_; }
  NetworkStatus status() const;

 private:
  bool loadCredentials();
  bool persist(const WifiProfiles& candidate);
  void queueConnection(uint8_t index);
  void startAttempt(uint32_t now);
  void startSetupAp();
  void stopSetupAp();
  void startNtpSync();

  DNSServer dns_;
  WifiProfiles profiles_;
  bool storageReady_ = false;
  uint8_t target_ = 0;
  uint32_t attemptAtMs_ = 0;
  // 只有主循环访问凭据表；天气任务通过 isConnected() 读取已确认的连接状态。
  std::atomic<bool> online_{false};
  char apSsid_[32] = "";
  char qrPayload_[64] = "";

  bool apActive_ = false;
  bool ntpStarted_ = false;
  bool reconnectPending_ = false;
  uint32_t reconnectAtMs_ = 0;
  uint32_t connectedAtMs_ = 0;
  uint32_t disconnectedAtMs_ = 0;

  bool qrManualActive_ = false;
  uint32_t qrManualExpireMs_ = 0;
};

}  // namespace net

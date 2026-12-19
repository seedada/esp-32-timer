#include "net/network_manager.h"
#include <Preferences.h>
#include <WiFi.h>
#include <time.h>

namespace net {

namespace {
constexpr const char* kNetNvsNamespace = "clock_v2_net";
constexpr uint32_t kApAutoCloseMs = 60000UL;
constexpr uint32_t kApAutoReopenMs = 20000UL;
constexpr uint16_t kMaxQrDurationSec = 300U;
constexpr time_t kValidEpochThreshold = 1704067200L;  // 2024-01-01 00:00:00 UTC
}  // namespace

void NetworkManager::begin() {
  uint32_t macLow = static_cast<uint32_t>(ESP.getEfuseMac() & 0xFFFFFFULL);
  snprintf(apSsid_, sizeof(apSsid_), "WeatherClock-%06lX", static_cast<unsigned long>(macLow));
  snprintf(qrPayload_, sizeof(qrPayload_), "WIFI:T:nopass;S:%s;;", apSsid_);

  // 禁止 ESP32 Wi-Fi 驱动把临时热点或旧配置写入默认 NVS 槽
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);

  loadCredentials();
  if (savedSsid_.length() > 0) {
    // 已配网时开机先仅跑 STA 模式，省下热点/DNS 约 30-40KB 内存给初次 TLS 握手；
    // 若 20 秒内未连上路由器，tick() 会自动打开开放热点供扫码重配
    WiFi.mode(WIFI_STA);
    delay(40);
    disconnectedAtMs_ = millis();
    WiFi.begin(savedSsid_.c_str(), savedPassword_.c_str());
    Serial.printf("[NET] connecting STA-only ssid=%s\n", savedSsid_.c_str());
  } else {
    WiFi.mode(WIFI_AP);
    delay(40);
    startSetupAp();
    Serial.printf("[NET] unconfigured; open setup AP=%s\n", apSsid_);
  }
}

void NetworkManager::loadCredentials() {
  Preferences prefs;
  if (!prefs.begin(kNetNvsNamespace, true)) {
    return;
  }
  savedSsid_ = prefs.getString("ssid", "");
  savedPassword_ = prefs.getString("pass", "");
  prefs.end();
}

void NetworkManager::startSetupAp() {
  if (apActive_) {
    return;
  }
  if (savedSsid_.length() > 0 && WiFi.getMode() == WIFI_STA) {
    WiFi.mode(WIFI_AP_STA);
    delay(30);
  }
  bool ok = WiFi.softAP(apSsid_);  // 配网二维码使用开放网络格式，热点配置需与之保持一致
  if (ok) {
    dns_.setErrorReplyCode(DNSReplyCode::NoError);
    dns_.start(53, "*", WiFi.softAPIP());
    apActive_ = true;
    Serial.printf("[NET] open AP started ssid=%s ip=%s\n",
                  apSsid_,
                  WiFi.softAPIP().toString().c_str());
  }
}

void NetworkManager::stopSetupAp() {
  if (!apActive_) {
    return;
  }
  dns_.stop();
  WiFi.softAPdisconnect(true);
  apActive_ = false;
  if (savedSsid_.length() > 0) {
    WiFi.mode(WIFI_STA);
  }
  Serial.println("[NET] setup AP auto-closed after stable STA connection");
}

void NetworkManager::startNtpSync() {
  if (ntpStarted_) {
    return;
  }
  configTzTime("CST-8", "ntp.aliyun.com", "cn.pool.ntp.org", "pool.ntp.org");
  ntpStarted_ = true;
  Serial.println("[NET] NTP sync started (UTC+8)");
}

void NetworkManager::tick() {
  uint32_t now = millis();
  if (apActive_) {
    dns_.processNextRequest();
  }
  if (qrManualActive_ && static_cast<int32_t>(qrManualExpireMs_ - now) <= 0) {
    qrManualActive_ = false;
  }
  if (reconnectPending_ && static_cast<int32_t>(now - reconnectAtMs_) >= 0) {
    reconnectPending_ = false;
    if (savedSsid_.length() > 0) {
      WiFi.mode(apActive_ ? WIFI_AP_STA : WIFI_STA);
      delay(30);
      WiFi.disconnect(false);
      WiFi.begin(savedSsid_.c_str(), savedPassword_.c_str());
      Serial.printf("[NET] reconnecting STA ssid=%s\n", savedSsid_.c_str());
    }
  }

  if (WiFi.status() == WL_CONNECTED) {
    disconnectedAtMs_ = 0;
    if (connectedAtMs_ == 0) {
      connectedAtMs_ = now;
      qrManualActive_ = false;
      Serial.printf("[NET] STA connected ip=%s rssi=%d\n",
                    WiFi.localIP().toString().c_str(),
                    WiFi.RSSI());
    }
    startNtpSync();
    if (apActive_ && !qrManualActive_ && (now - connectedAtMs_) >= kApAutoCloseMs) {
      stopSetupAp();
    }
  } else {
    connectedAtMs_ = 0;
    if (savedSsid_.length() > 0) {
      if (disconnectedAtMs_ == 0) {
        disconnectedAtMs_ = now;
      }
      if (!apActive_ && (now - disconnectedAtMs_) >= kApAutoReopenMs) {
        startSetupAp();
      }
    }
  }
}

bool NetworkManager::saveCredentials(const String& ssid,
                                     const String& password,
                                     bool keepExistingPassword) {
  if (ssid.length() < 1 || ssid.length() > 32) {
    return false;
  }
  String finalPass = (keepExistingPassword && ssid == savedSsid_) ? savedPassword_ : password;
  if (finalPass.length() != 0 && (finalPass.length() < 8 || finalPass.length() > 63)) {
    return false;
  }
  Preferences prefs;
  if (!prefs.begin(kNetNvsNamespace, false)) {
    return false;
  }
  prefs.putString("ssid", ssid);
  prefs.putString("pass", finalPass);
  prefs.end();

  savedSsid_ = ssid;
  savedPassword_ = finalPass;
  connectedAtMs_ = 0;
  disconnectedAtMs_ = 0;
  qrManualActive_ = false;
  ntpStarted_ = false;
  reconnectPending_ = true;
  reconnectAtMs_ = millis() + 800UL;
  return true;
}

void NetworkManager::showQrOverlay(uint16_t durationSeconds) {
  uint16_t sec = durationSeconds == 0 ? 60U : durationSeconds;
  if (sec > kMaxQrDurationSec) sec = kMaxQrDurationSec;
  startSetupAp();
  qrManualActive_ = true;
  qrManualExpireMs_ = millis() + static_cast<uint32_t>(sec) * 1000UL;
}

void NetworkManager::hideQrOverlay() {
  qrManualActive_ = false;
}

bool NetworkManager::isShowingQr() const {
  if (savedSsid_.length() == 0) {
    return true;
  }
  return qrManualActive_ && static_cast<int32_t>(qrManualExpireMs_ - millis()) > 0;
}

bool NetworkManager::isConnected() const {
  return WiFi.status() == WL_CONNECTED;
}

NetworkStatus NetworkManager::status() const {
  NetworkStatus s;
  s.configured = savedSsid_.length() > 0;
  s.connected = isConnected();
  s.apActive = apActive_;
  s.showingQr = isShowingQr();
  s.ntpConfigured = ntpStarted_;
  s.timeSynced = (time(nullptr) >= kValidEpochThreshold);
  s.rssi = s.connected ? WiFi.RSSI() : 0;
  strlcpy(s.ssid, savedSsid_.c_str(), sizeof(s.ssid));
  s.hasPassword = savedPassword_.length() > 0;
  String ip = s.connected ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
  strlcpy(s.ip, ip.c_str(), sizeof(s.ip));
  strlcpy(s.apSsid, apSsid_, sizeof(s.apSsid));
  strlcpy(s.apIp, WiFi.softAPIP().toString().c_str(), sizeof(s.apIp));
  strlcpy(s.qrPayload, qrPayload_, sizeof(s.qrPayload));
  return s;
}

}  // namespace net

#include "net/network_manager.h"
#include <nvs.h>
#include <WiFi.h>
#include <time.h>

namespace net {
namespace {
constexpr const char* kNetNvsNamespace = "clock_v2_net";
constexpr const char* kProfilesKey = "profiles";
constexpr uint32_t kAttemptMs = 12000UL;
constexpr uint32_t kApAutoCloseMs = 60000UL;
constexpr uint32_t kApAutoReopenMs = 20000UL;
constexpr uint16_t kMaxQrDurationSec = 300U;
constexpr time_t kValidEpochThreshold = 1704067200L;
}  // namespace

void NetworkManager::begin() {
  uint32_t macLow = static_cast<uint32_t>(ESP.getEfuseMac() & 0xFFFFFFULL);
  snprintf(apSsid_, sizeof(apSsid_), "WeatherClock-%06lX", static_cast<unsigned long>(macLow));
  snprintf(qrPayload_, sizeof(qrPayload_), "WIFI:T:nopass;S:%s;;", apSsid_);

  // 驱动自行重连会与 tick 的候选网络轮换竞争，也不能让驱动另存一份密码。
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  storageReady_ = loadCredentials();
  if (savedCount()) {
    target_ = profiles_.preferred;
    disconnectedAtMs_ = millis();
    startAttempt(disconnectedAtMs_);
  } else {
    WiFi.mode(WIFI_AP);
    startSetupAp();
  }
}

bool NetworkManager::loadCredentials() {
  nvs_handle_t handle;
  esp_err_t result = nvs_open(kNetNvsNamespace, NVS_READONLY, &handle);
  if (result == ESP_ERR_NVS_NOT_FOUND) return true;
  if (result != ESP_OK) return false;

  WifiProfiles loaded{};
  size_t size = sizeof(loaded);
  result = nvs_get_blob(handle, kProfilesKey, &loaded, &size);
  bool ok = result == ESP_OK && size == sizeof(loaded) && loaded.valid();
  // 空表也代表用户明确删除了最后一个网络。只有新键不存在时才读取旧版凭据。
  if (result == ESP_ERR_NVS_NOT_FOUND) {
    char ssid[33] = {};
    char pass[64] = {};
    size = sizeof(ssid);
    result = nvs_get_str(handle, "ssid", ssid, &size);
    ok = result == ESP_ERR_NVS_NOT_FOUND || (result == ESP_OK && !ssid[0]);
    if (result == ESP_OK && ssid[0]) {
      size = sizeof(pass);
      result = nvs_get_str(handle, "pass", pass, &size);
      ok = (result == ESP_OK || result == ESP_ERR_NVS_NOT_FOUND) && loaded.upsert(ssid, pass, false);
    }
  }
  nvs_close(handle);
  if (ok) profiles_ = loaded;
  return ok;
}

// candidate 是修改后的完整副本。例如删除最后一项也写入空表，避免断电后恢复旧键。
bool NetworkManager::persist(const WifiProfiles& candidate) {
  if (!storageReady_) return false;
  nvs_handle_t handle;
  if (nvs_open(kNetNvsNamespace, NVS_READWRITE, &handle) != ESP_OK) return false;
  bool ok = nvs_set_blob(handle, kProfilesKey, &candidate, sizeof(candidate)) == ESP_OK &&
            nvs_commit(handle) == ESP_OK;
  if (ok) {
    profiles_ = candidate;
    // 旧凭据在新表落盘前仍是唯一副本，不能提前擦除。
    nvs_erase_key(handle, "ssid");
    nvs_erase_key(handle, "pass");
    nvs_commit(handle);
  }
  nvs_close(handle);
  return ok;
}

void NetworkManager::startSetupAp() {
  if (apActive_) return;
  if (savedCount() && WiFi.getMode() == WIFI_STA) WiFi.mode(WIFI_AP_STA);
  if (WiFi.softAP(apSsid_)) {
    dns_.setErrorReplyCode(DNSReplyCode::NoError);
    dns_.start(53, "*", WiFi.softAPIP());
    apActive_ = true;
  }
}

void NetworkManager::stopSetupAp() {
  if (!apActive_) return;
  dns_.stop();
  WiFi.softAPdisconnect(true);
  apActive_ = false;
  if (savedCount()) WiFi.mode(WIFI_STA);
  Serial.println("[NET] setup AP auto-closed after stable STA connection");
}

void NetworkManager::startNtpSync() {
  if (ntpStarted_) return;
  configTzTime("CST-8", "ntp.aliyun.com", "cn.pool.ntp.org", "pool.ntp.org");
  ntpStarted_ = true;
  Serial.println("[NET] NTP sync started (UTC+8)");
}

// index 为新目标在表内的位置；例如删除最后一项时传 0，等 HTTP 应答送出再停 STA。
void NetworkManager::queueConnection(uint8_t index) {
  target_ = index;
  if (online_ || !reconnectPending_) disconnectedAtMs_ = millis();
  online_ = false;
  qrManualActive_ = false;
  ntpStarted_ = false;
  reconnectPending_ = true;
  reconnectAtMs_ = millis() + 800UL;
}

void NetworkManager::startAttempt(uint32_t now) {
  attemptAtMs_ = now;
  WiFi.mode(apActive_ ? WIFI_AP_STA : WIFI_STA);
  // 常供电时钟以接收延迟优先，重连切回 STA 时也不等待下一次省电唤醒。
  WiFi.setSleep(false);
  WiFi.disconnect(false);
  const auto& entry = profiles_.entries[target_];
  WiFi.begin(entry.ssid, entry.password);
}

void NetworkManager::tick() {
  uint32_t now = millis();
  if (apActive_) dns_.processNextRequest();
  if (qrManualActive_ && static_cast<int32_t>(qrManualExpireMs_ - now) <= 0) {
    qrManualActive_ = false;
  }
  if (reconnectPending_) {
    if (static_cast<int32_t>(now - reconnectAtMs_) < 0) return;
    reconnectPending_ = false;
    if (savedCount()) {
      startAttempt(now);
      return;
    }
    WiFi.disconnect(false);
    WiFi.mode(WIFI_AP);
  }
  if (!savedCount()) {
    startSetupAp();
    return;
  }

  // HTTP 应答期间旧 STA 可能仍在线，只在主循环核对实际连接的网络。
  if (WiFi.status() == WL_CONNECTED && (online_ || WiFi.SSID() == profiles_.entries[target_].ssid)) {
    if (!online_) {
      online_ = true;
      connectedAtMs_ = now;
      qrManualActive_ = false;
      if (profiles_.preferred != target_) {
        WifiProfiles next = profiles_;
        next.preferred = target_;
        if (!persist(next)) Serial.println("[NET] cannot persist preferred network");
      }
    }
    startNtpSync();
    if (apActive_ && !qrManualActive_ && now - connectedAtMs_ >= kApAutoCloseMs) stopSetupAp();
    return;
  }

  // 断线先重试当前网络。轮换只重置单次尝试计时，不能让配网热点一直等不到 20 秒。
  if (online_) {
    online_ = false;
    disconnectedAtMs_ = now;
    startAttempt(now);
  } else if (now - attemptAtMs_ >= kAttemptMs) {
    target_ = profiles_.next(target_);
    startAttempt(now);
  }
  if (!apActive_ && now - disconnectedAtMs_ >= kApAutoReopenMs) startSetupAp();
}

bool NetworkManager::saveCredentials(const String& ssid, const String& password, bool keepExistingPassword) {
  if (ssid.length() != strlen(ssid.c_str()) || password.length() != strlen(password.c_str())) return false;
  WifiProfiles next = profiles_;
  if (!next.upsert(ssid.c_str(), password.c_str(), keepExistingPassword) || !persist(next)) return false;
  return connectSaved(ssid);
}

bool NetworkManager::connectSaved(const String& ssid) {
  int index = profiles_.find(ssid.c_str());
  if (index < 0) return false;
  queueConnection(index);
  return true;
}

bool NetworkManager::forgetSaved(const String& ssid) {
  int index = profiles_.find(ssid.c_str());
  if (index < 0) return false;
  WifiProfiles next = profiles_;
  next.erase(index);
  if (!persist(next)) return false;
  if (index == target_) queueConnection(profiles_.preferred);
  else if (index < target_) --target_;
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
  if (!savedCount()) return true;
  return qrManualActive_ && static_cast<int32_t>(qrManualExpireMs_ - millis()) > 0;
}

bool NetworkManager::isConnected() const {
  return online_.load();
}

NetworkStatus NetworkManager::status() const {
  NetworkStatus s;
  s.configured = savedCount() > 0;
  s.connected = isConnected();
  s.apActive = apActive_;
  s.showingQr = isShowingQr();
  s.ntpConfigured = ntpStarted_;
  s.timeSynced = (time(nullptr) >= kValidEpochThreshold);
  s.rssi = s.connected ? WiFi.RSSI() : 0;
  if (s.configured) strlcpy(s.ssid, profiles_.entries[target_].ssid, sizeof(s.ssid));
  s.hasPassword = savedHasPassword(target_);
  String ip = s.connected ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
  strlcpy(s.ip, ip.c_str(), sizeof(s.ip));
  strlcpy(s.apSsid, apSsid_, sizeof(s.apSsid));
  strlcpy(s.apIp, WiFi.softAPIP().toString().c_str(), sizeof(s.apIp));
  strlcpy(s.qrPayload, qrPayload_, sizeof(s.qrPayload));
  return s;
}
}  // namespace net

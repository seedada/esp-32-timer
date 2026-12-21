#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include "net/network_manager.h"
#include "net/weather_types.h"

namespace net {

/**
 * 功能：低内存多源天气后台服务（默认 Open-Meteo 免 Key，备选高德免费 Key 与墨迹流式解析）。
 * 原因：所有 HTTPS 都在独立后台任务执行并使用内嵌 5 张长期根证书，避免阻塞 WebServer 或因叶证书续期失效。
 */
class WeatherService {
 public:
  void begin(NetworkManager& network);
  void tick();

  WeatherConfig config() const;
  /** 局部保存前需确认快照可用，例：if (!readConfig(next)) 返回忙碌；out 为当前配置。 */
  bool readConfig(WeatherConfig& out) const;
  WeatherState state() const;
  bool hasCustomCa() const;

  bool updateConfig(const WeatherConfig& next, bool keepExistingAmapKey);
  bool saveCustomCa(const String& pem, String& errorOut);
  void clearCustomCa();
  void requestRefresh();

 private:
  void loadConfig();
  void loadCustomCa();
  static void workerEntry(void* arg);
  void runWorker();
  bool fetchCurrentProvider(const WeatherConfig& cfg, const char* customCaPem, WeatherState& out);
  bool fetchOpenMeteo(const WeatherConfig& cfg, const char* caPem, WeatherState& out);
  bool fetchAmap(const WeatherConfig& cfg, const char* caPem, WeatherState& out);
  bool fetchMoji(const WeatherConfig& cfg, const char* caPem, WeatherState& out);

  NetworkManager* network_ = nullptr;
  SemaphoreHandle_t lock_ = nullptr;
  TaskHandle_t task_ = nullptr;

  // 切换城市或天气源时，旧请求可能仍在传输，不能让它覆盖新配置的结果。
  uint32_t configRevision_ = 0;
  WeatherConfig config_;
  WeatherState state_;
  String customCaPem_;

  // 缓存高德 6 位行政区编码，避免每次刷新重复发起地理逆编码 HTTPS 握手
  char cachedAmapAdcode_[8] = "";
  double cachedAmapLat_ = 0.0;
  double cachedAmapLon_ = 0.0;

  volatile bool refreshRequested_ = false;
  uint32_t lastAttemptMs_ = 0;
};

}  // namespace net

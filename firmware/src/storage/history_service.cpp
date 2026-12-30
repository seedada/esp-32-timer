#include "storage/history_service.h"
#include "hardware/tf_card_driver.h"
#include <Preferences.h>
#include "history_file.h"
#include <time.h>

namespace storage {
namespace {
constexpr char kPrefsNs[] = "clock_v2_hist";
constexpr time_t kMinValidEpoch = 1704067200L;

// FatFs 可区分目录已存在与介质错误，无须先 exists。例：prepareDirectory("0:/hist3")。
bool prepareDirectory(const char* path) {
  FRESULT result = f_mkdir(path);
  return result == FR_OK || result == FR_EXIST;
}
}

void HistoryService::begin(HardwareManager& hardware, net::WeatherService& weather) {
  hardware_ = &hardware;
  weather_ = &weather;
  boot_ = esp_random();
  loadConfig();
  tfCard.restoreProbeState(state_.probeOk, state_.probeEpoch, state_.probeMsg, state_.lastWriteError);
  refreshCurrentLogMeta();
  lastSampleMs_ = millis();
}

// 只沿用设置和门禁，不把旧 CSV 成功时间带进新日志。
void HistoryService::loadConfig() {
  Preferences prefs;
  if (!prefs.begin(kPrefsNs, true)) return;
  auto& s = state_;
  s.probeOk = prefs.getBool("probeOk", false);
  s.writeEnabled = s.probeOk && prefs.getBool("writeEn", false);
  uint32_t interval = prefs.getUInt("interval", kHistoryDefaultIntervalSec);
  if (interval >= kHistoryMinIntervalSec && interval <= kHistoryMaxIntervalSec) s.intervalSec = interval;
  s.probeEpoch = prefs.getUInt("probeEp", 0);
  strlcpy(s.probeMsg, prefs.getString("probeMsg", "").c_str(), sizeof(s.probeMsg));
  strlcpy(s.lastWriteError, prefs.getString("lastErr", "").c_str(), sizeof(s.lastWriteError));
  prefs.end();
}

void HistoryService::persistConfig() const {
  Preferences prefs;
  if (!prefs.begin(kPrefsNs, false)) return;
  prefs.putBool("writeEn", state_.writeEnabled);
  prefs.putUInt("interval", state_.intervalSec);
  prefs.putBool("probeOk", state_.probeOk);
  prefs.putUInt("probeEp", state_.probeEpoch);
  prefs.putString("probeMsg", state_.probeMsg);
  prefs.putString("lastErr", state_.lastWriteError);
  prefs.end();
}

/** day 是北京时间日序号，out 容量 capacity 含末尾零。例如 formatDailyPath(historyDay(now), path, sizeof(path))。
 * 用 UTC 分解已平移的日期，不依赖启动时网络服务是否已经设置 TZ。 */
void HistoryService::formatDailyPath(uint32_t day, char* out, size_t capacity) {
  time_t stamp = time_t(day * 86400UL);
  struct tm calendar;
  gmtime_r(&stamp, &calendar);
  strftime(out, capacity, "/hist3/%Y%m/%d.bin", &calendar);
}

void HistoryService::refreshCurrentLogMeta() {
  time_t now = time(nullptr);
  state_.currentLogBytes = 0;
  if (now < kMinValidEpoch) return;
  formatDailyPath(historyDay(now), state_.currentLogPath, sizeof(state_.currentLogPath));
  if (!tfCard.diagnostic().mounted) return;
  TfCardDriver::ScopedReadLock lock(tfCard, 50);
  if (!lock.locked()) return;
  fs::File file = tfCard.open(state_.currentLogPath, FILE_READ);
  if (file) {
    state_.currentLogBytes = file.size();
    file.close();
  }
}

HistoryStatus HistoryService::status() const {
  HistoryStatus s = state_;
  s.writeFaulted = tfCard.isWriteFaulted();
  s.ramCount = ring_.size();
  s.tfMounted = tfCard.diagnostic().mounted;
  s.tfReadOnly = tfCard.diagnostic().readOnly;
  return s;
}

bool HistoryService::updateConfig(bool hasWriteEnabled, bool writeEnabled, bool hasInterval,
                                  uint32_t intervalSec, String& errorOut) {
  if (hasInterval && (intervalSec < kHistoryMinIntervalSec || intervalSec > kHistoryMaxIntervalSec)) {
    errorOut = "采样间隔需在 60 到 86400 秒之间";
    return false;
  }
  if (hasWriteEnabled && writeEnabled) {
    if (!tfCard.diagnostic().mounted) errorOut = "TF 卡未挂载";
    else if (!state_.probeOk || tfCard.isWriteFaulted()) errorOut = "请先通过写入安全自检";
    if (errorOut.length()) return false;
    state_.lastWriteError[0] = 0;
    tfCard.setLastWriteError("");
  }
  if (hasInterval) state_.intervalSec = intervalSec;
  if (hasWriteEnabled) state_.writeEnabled = writeEnabled;
  persistConfig();
  return true;
}

bool HistoryService::runProbe(String& errorOut) {
  time_t now = time(nullptr);
  state_.probeEpoch = now >= kMinValidEpoch ? now : 0;
  String msg;
  state_.probeOk = tfCard.runWriteProbe(state_.probeEpoch, msg) && !tfCard.isWriteFaulted();
  strlcpy(state_.probeMsg, state_.probeOk ? "写读校验通过" : "写入自检失败", sizeof(state_.probeMsg));
  state_.lastWriteError[0] = 0;
  if (!state_.probeOk) {
    state_.writeEnabled = false;
    errorOut = msg.length() ? msg : String(state_.probeMsg);
    strlcpy(state_.lastWriteError, errorOut.c_str(), sizeof(state_.lastWriteError));
  }
  persistConfig();
  return state_.probeOk;
}

void HistoryService::tick() {
  time_t now = time(nullptr);
  if (!hardware_ || !weather_ || now < kMinValidEpoch) return;
  char expectedPath[32];
  formatDailyPath(historyDay(now), expectedPath, sizeof(expectedPath));
  if (strcmp(expectedPath, state_.currentLogPath) != 0) {
    refreshCurrentLogMeta();
  }
  const uint32_t elapsed = millis() - lastSampleMs_;
  if (elapsed < (ring_.size() ? state_.intervalSec * 1000UL : 5000UL)) return;
  lastSampleMs_ = millis();
  const auto& sensor = hardware_->sensor().reading();
  const auto weather = weather_->state();
  bool fresh = weather.valid && weather.updatedEpoch > 0 && now >= weather.updatedEpoch &&
               now - weather.updatedEpoch <= 3600;
  HistoryRecord record = encodeRecord(now, sensor.hasTemperature ? sensor.temperatureC : NAN,
      sensor.humidityValid() ? sensor.humidityPct : NAN, fresh ? weather.tempC : NAN,
      fresh && weather.hasHumidity ? weather.humidityPct : NAN, sensor.hasPressure ? sensor.pressureKpa : NAN);
  if (!hasReading(record)) return;
  HistorySample& sample = ring_.push(record);
  if (state_.writeEnabled && state_.probeOk && !tfCard.isWriteFaulted() && tfCard.diagnostic().mounted) {
    if (!appendSampleToTf(sample)) {
      ++structure_;
      if (tfCard.isWriteFaulted()) {
        state_.writeEnabled = state_.probeOk = false;
        persistConfig();
      }
    }
  }
}

/** sample 已在环中；只有同步、关闭和回锁全部成功后才能把它从 RAM 补充段排除。
 * 示例：appendSampleToTf(ring_.push(record))。失败的整条写入保留位置供只读核对，不自动重发。 */
bool HistoryService::appendSampleToTf(HistorySample& sample) {
  auto fail = [&](const char* reason) {
    strlcpy(state_.lastWriteError, reason, sizeof(state_.lastWriteError));
    return false;
  };
  if (ESP.getMaxAllocHeap() < 32768UL) return fail("堆内存偏紧，仅保存内存");
  bool ok = false;
  {
    TfCardDriver::ScopedWriteUnlock guard(tfCard, 50);
    if (!guard.writable()) return fail("TF 只读或总线忙");
    char path[40], month[24];
    snprintf(path, sizeof(path), "%c:%s", tfCard.volume(), state_.currentLogPath);
    strlcpy(month, path, sizeof(month));
    *strrchr(month, '/') = 0;
    if (monthMount_ != tfCard.generation() || strcmp(month, month_)) {
      char root[16];
      snprintf(root, sizeof(root), "%c:%s", tfCard.volume(), kHistoryDirPath);
      if (!prepareDirectory(root) || !prepareDirectory(month)) {
        tfCard.setWriteFault("创建日志目录失败");
        return fail("创建日志目录失败，请自检");
      }
      strlcpy(month_, month, sizeof(month_));
      monthMount_ = tfCard.generation();
    }
    FIL& file = historyFile();
    if (f_open(&file, path, FA_OPEN_ALWAYS | FA_READ | FA_WRITE) == FR_OK) {
      const uint32_t size = f_size(&file);
      const uint32_t offset = size - size % 16;
      state_.currentLogBytes = size;
      if (offset >= kHistoryMaxFileBytes) {
        if (f_close(&file) != FR_OK) tfCard.setWriteFault("关闭日志失败");
        return fail("当天日志已满");
      }
      ok = f_lseek(&file, offset) == FR_OK && f_tell(&file) == offset;
      if (ok && size != offset) {
        ++structure_;
        ok = f_truncate(&file) == FR_OK && f_sync(&file) == FR_OK;
      }
      if (ok) {
        sample.slot = kUncertain | (offset / 16);
        UINT written = 0;
        ok = f_write(&file, sample.record.bytes, 16, &written) == FR_OK && written == 16 && f_sync(&file) == FR_OK;
      }
      state_.currentLogBytes = f_size(&file);
      if (f_close(&file) != FR_OK) ok = false;
    }
  }
  if (!ok || tfCard.isWriteFaulted()) {
    tfCard.setWriteFault("日志写入失败，请重新自检");
    return fail("日志写入失败，请重新自检");
  }
  sample.slot &= ~kUncertain;
  state_.lastWriteEpoch = recordEpoch(sample.record);
  state_.lastWriteError[0] = 0;
  return true;
}
}  // namespace storage

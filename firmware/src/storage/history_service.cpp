#include "storage/history_service.h"
#include "hardware/tf_card_driver.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <FS.h>
#include <Preferences.h>
#include <time.h>

namespace storage {
using fs::File;
namespace {

constexpr const char* kPrefsNs = "clock_v2_hist";
constexpr time_t kMinValidEpoch = 1704067200L;  // 2024-01-01 00:00:00 UTC

void formatLocalTime(uint32_t epoch, char out[24]) {
  time_t t = static_cast<time_t>(epoch);
  struct tm info;
  localtime_r(&t, &info);
  snprintf(out,
           24,
           "%04d-%02d-%02d %02d:%02d:%02d",
           info.tm_year + 1900,
           info.tm_mon + 1,
           info.tm_mday,
           info.tm_hour,
           info.tm_min,
           info.tm_sec);
}

// 固定栈缓冲读取单行，遇到超长行时丢弃至换行符，避免 String 反复扩容碎片化堆内存
bool readLineBounded(File& file, char* buf, size_t cap, bool& gotAny) {
  gotAny = false;
  if (!buf || cap < 2) {
    return false;
  }
  size_t pos = 0;
  while (file.available()) {
    int c = file.read();
    if (c < 0) {
      break;
    }
    gotAny = true;
    if (c == '\n') {
      break;
    }
    if (c == '\r') {
      continue;
    }
    if (pos + 1 < cap) {
      buf[pos++] = static_cast<char>(c);
    }
  }
  buf[pos] = '\0';
  return gotAny;
}

bool looksLikeHeaderLine(const char* line) {
  if (!line || line[0] == '\0') {
    return false;
  }
  char day[9];
  if (extractRowDateDigits(line, day)) {
    return false;
  }
  // 跳过 BOM 后若首字符是字母或高字节汉字，视为表头行保留给浏览器智能解析
  const unsigned char* p = reinterpret_cast<const unsigned char*>(line);
  if (p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) {
    p += 3;
  }
  while (*p == ' ' || *p == '\t' || *p == '"') {
    ++p;
  }
  return isalpha(*p) || *p >= 0x80;
}

bool matchesDateFilter(const char* line, const char* beginDate, const char* endDate) {
  if ((!beginDate || beginDate[0] == '\0') && (!endDate || endDate[0] == '\0')) {
    return true;
  }
  char day[9];
  if (!extractRowDateDigits(line, day)) {
    return false;
  }
  if (beginDate && beginDate[0] != '\0' && strcmp(day, beginDate) < 0) {
    return false;
  }
  if (endDate && endDate[0] != '\0' && strcmp(day, endDate) > 0) {
    return false;
  }
  return true;
}

void formatFloatOrEmpty(float value, int decimals, char* out, size_t cap) {
  if (!isfinite(value)) {
    out[0] = '\0';
    return;
  }
  snprintf(out, cap, "%.*f", decimals, static_cast<double>(value));
}

}  // namespace

void HistoryService::begin(HardwareManager& hardware, net::WeatherService& weather) {
  hardware_ = &hardware;
  weather_ = &weather;
  ring_.clear();
  loadConfig();
  tfCard.restoreProbeState(probeOk_, probeEpoch_, probeMsg_, lastWriteError_);
  // 若 TF 未挂载则本次不视为可写，但不擦除用户的 NVS 开关意图
  refreshCurrentLogMeta();
  lastSampleMs_ = millis();
  hasSampled_ = false;
}

void HistoryService::loadConfig() {
  Preferences prefs;
  if (!prefs.begin(kPrefsNs, true)) {
    return;
  }
  writeEnabled_ = prefs.getBool("writeEn", false);
  uint32_t interval = prefs.getUInt("interval", kHistoryDefaultIntervalSec);
  if (interval < kHistoryMinIntervalSec || interval > kHistoryMaxIntervalSec) {
    interval = kHistoryDefaultIntervalSec;
  }
  intervalSec_ = interval;
  probeOk_ = prefs.getBool("probeOk", false);
  probeEpoch_ = prefs.getUInt("probeEp", 0);
  strlcpy(probeMsg_, prefs.getString("probeMsg", "").c_str(), sizeof(probeMsg_));
  strlcpy(lastWriteError_, prefs.getString("lastErr", "").c_str(), sizeof(lastWriteError_));
  lastWriteEpoch_ = prefs.getUInt("lastWrEp", 0);
  prefs.end();

  if (!probeOk_ && writeEnabled_) {
    writeEnabled_ = false;
  }
}

void HistoryService::persistConfig() const {
  Preferences prefs;
  if (!prefs.begin(kPrefsNs, false)) {
    return;
  }
  prefs.putBool("writeEn", writeEnabled_);
  prefs.putUInt("interval", intervalSec_);
  prefs.putBool("probeOk", probeOk_);
  prefs.putUInt("probeEp", probeEpoch_);
  prefs.putString("probeMsg", probeMsg_);
  prefs.putString("lastErr", lastWriteError_);
  prefs.putUInt("lastWrEp", lastWriteEpoch_);
  prefs.end();
}

void HistoryService::formatDailyPath(uint32_t epoch, char* out, size_t outCap) const {
  time_t t = static_cast<time_t>(epoch);
  struct tm info;
  localtime_r(&t, &info);
  snprintf(out,
           outCap,
           "%s/day_%04d%02d%02d.csv",
           kHistoryDirPath,
           info.tm_year + 1900,
           info.tm_mon + 1,
           info.tm_mday);
}

void HistoryService::refreshCurrentLogMeta() {
  time_t now = time(nullptr);
  if (now >= kMinValidEpoch) {
    formatDailyPath(static_cast<uint32_t>(now), currentLogPath_, sizeof(currentLogPath_));
  } else {
    strlcpy(currentLogPath_, "/clock_v2/day_pending.csv", sizeof(currentLogPath_));
  }
  currentLogBytes_ = 0;
  if (!tfCard.diagnostic().mounted || now < kMinValidEpoch) {
    return;
  }
  TfCardDriver::ScopedReadLock lock(tfCard, 2000);
  if (!lock.locked()) {
    return;
  }
  // VFS 的 exists 也会打开文件。首次校时或跨日时只读一次，尚未创建的日志保持 0 字节。
  File f = tfCard.open(currentLogPath_, FILE_READ);
  if (f) {
    currentLogBytes_ = static_cast<uint32_t>(f.size());
    f.close();
  }
}

HistoryStatus HistoryService::status() const {
  HistoryStatus s;
  s.writeEnabled = writeEnabled_;
  s.intervalSec = intervalSec_;
  s.probeOk = probeOk_;
  s.probeEpoch = probeEpoch_;
  strlcpy(s.probeMsg, probeMsg_, sizeof(s.probeMsg));
  s.writeFaulted = tfCard.isWriteFaulted();
  strlcpy(s.lastWriteError, lastWriteError_, sizeof(s.lastWriteError));
  s.lastWriteEpoch = lastWriteEpoch_;
  s.ramCount = static_cast<uint32_t>(ring_.size());
  s.tfMounted = tfCard.diagnostic().mounted;
  s.tfReadOnly = tfCard.diagnostic().readOnly;
  strlcpy(s.currentLogPath, currentLogPath_, sizeof(s.currentLogPath));
  s.currentLogBytes = currentLogBytes_;
  s.maxFileBytes = kHistoryMaxFileBytes;
  return s;
}

bool HistoryService::updateConfig(bool hasWriteEnabled,
                                  bool writeEnabled,
                                  bool hasInterval,
                                  uint32_t intervalSec,
                                  String& errorOut) {
  if (hasInterval) {
    if (intervalSec < kHistoryMinIntervalSec || intervalSec > kHistoryMaxIntervalSec) {
      errorOut = "采样间隔需在 60 到 86400 秒之间";
      return false;
    }
  }
  if (hasWriteEnabled && writeEnabled) {
    if (!tfCard.diagnostic().mounted) {
      errorOut = "TF 卡未挂载，无法开启写入";
      return false;
    }
    if (!probeOk_) {
      errorOut = "请先执行一次「写入安全自检」并通过校验";
      return false;
    }
    if (tfCard.isWriteFaulted()) {
      errorOut = "检测到写入故障已锁定只读，请重新自检后再开启";
      return false;
    }
  }

  if (hasInterval) {
    intervalSec_ = intervalSec;
  }
  if (hasWriteEnabled) {
    writeEnabled_ = writeEnabled;
    if (writeEnabled_) {
      lastWriteError_[0] = '\0';
      tfCard.setLastWriteError("");
    }
  }
  // 配置和自检都不改当天 CSV；日志大小由跨日检查和追加写入维护。
  persistConfig();
  return true;
}

bool HistoryService::runProbe(String& errorOut) {
  time_t now = time(nullptr);
  uint32_t epoch = now >= kMinValidEpoch ? static_cast<uint32_t>(now) : 0;
  String msg;
  bool ok = tfCard.runWriteProbe(epoch, msg);
  probeOk_ = ok;
  probeEpoch_ = epoch;
  strlcpy(probeMsg_, ok ? "写读校验通过" : "写入自检失败", sizeof(probeMsg_));
  if (!ok) {
    // 自检失败自动关闭写入开关并持久化，防止下次启动继续尝试写卡
    writeEnabled_ = false;
    strlcpy(lastWriteError_, msg.c_str(), sizeof(lastWriteError_));
    errorOut = msg;
  } else {
    lastWriteError_[0] = '\0';
  }
  persistConfig();
  return ok;
}

void HistoryService::tick() {
  if (!hardware_ || !weather_) {
    return;
  }
  time_t now = time(nullptr);
  if (now < kMinValidEpoch) {
    return;
  }
  // 校时完成或跨日时自动同步当天日志路径与文件大小，即使写入开关关闭也能显示真实占用
  char expectedPath[32];
  formatDailyPath(static_cast<uint32_t>(now), expectedPath, sizeof(expectedPath));
  if (strcmp(expectedPath, currentLogPath_) != 0) {
    refreshCurrentLogMeta();
  }
  uint32_t elapsedMs = static_cast<uint32_t>(millis() - lastSampleMs_);
  // 首次校时后允许尽快采入第一条内存样本（满 5s 即可）
  uint32_t requiredMs = hasSampled_ ? intervalSec_ * 1000UL : 5000UL;
  if (elapsedMs < requiredMs) {
    return;
  }
  lastSampleMs_ = millis();

  const SensorReading& sensor = hardware_->sensor().reading();
  net::WeatherState ws = weather_->state();
  bool hasOutdoor = ws.valid && ws.updatedEpoch > 0 && (now >= ws.updatedEpoch) &&
                    (now - ws.updatedEpoch <= 3600);

  const bool hasIndoorHumidity = sensor.humidityValid();
  if (!sensor.hasTemperature && !hasIndoorHumidity && !sensor.hasPressure && !hasOutdoor) {
    return;
  }
  hasSampled_ = true;

  HistorySample sample;
  sample.epoch = static_cast<uint32_t>(now);
  sample.indoorC = sensor.hasTemperature ? sensor.temperatureC : NAN;
  sample.indoorHum = hasIndoorHumidity ? sensor.humidityPct : NAN;
  sample.pressureKpa = sensor.hasPressure ? sensor.pressureKpa : NAN;
  sample.outdoorC = hasOutdoor ? ws.tempC : NAN;
  sample.outdoorHum = (hasOutdoor && ws.hasHumidity) ? static_cast<float>(ws.humidityPct) : NAN;
  ring_.push(sample);

  if (writeEnabled_ && probeOk_ && !tfCard.isWriteFaulted() && tfCard.diagnostic().mounted) {
    appendSampleToTf(sample, hasOutdoor ? ws.description : "");
  }
}

bool HistoryService::appendSampleToTf(const HistorySample& sample, const char* weatherDesc) {
  if (ESP.getMaxAllocHeap() < 32768UL) {
    strlcpy(lastWriteError_, "堆内存偏紧，本轮仅保存内存", sizeof(lastWriteError_));
    return false;
  }
  char path[32];
  formatDailyPath(sample.epoch, path, sizeof(path));
  strlcpy(currentLogPath_, path, sizeof(currentLogPath_));

  char timeBuf[24];
  formatLocalTime(sample.epoch, timeBuf);
  char inTemp[16], inHum[16], outTemp[16], outHum[16], pres[16], safeDesc[40];
  formatFloatOrEmpty(sample.indoorC, 1, inTemp, sizeof(inTemp));
  formatFloatOrEmpty(sample.indoorHum, 1, inHum, sizeof(inHum));
  formatFloatOrEmpty(sample.outdoorC, 1, outTemp, sizeof(outTemp));
  formatFloatOrEmpty(sample.outdoorHum, 0, outHum, sizeof(outHum));
  formatFloatOrEmpty(sample.pressureKpa, 2, pres, sizeof(pres));
  sanitizeCsvTextField(weatherDesc, safeDesc, sizeof(safeDesc));

  char line[160];
  int lineLen = snprintf(line,
                         sizeof(line),
                         "%s,%s,%s,%s,%s,%s,%s\r\n",
                         timeBuf,
                         inTemp,
                         inHum,
                         outTemp,
                         outHum,
                         pres,
                         safeDesc);
  if (lineLen <= 0 || static_cast<size_t>(lineLen) >= sizeof(line)) {
    return false;
  }

  bool ok = false;
  {
    TfCardDriver::ScopedWriteUnlock guard(tfCard, 5000);
    if (!guard.writable()) {
      strlcpy(lastWriteError_, "TF 处于只读锁定或总线忙", sizeof(lastWriteError_));
      return false;
    }
    if (!tfCard.exists(kHistoryDirPath) && !tfCard.mkdir(kHistoryDirPath)) {
      strlcpy(lastWriteError_, "创建 /clock_v2 目录失败", sizeof(lastWriteError_));
      tfCard.setWriteFault(lastWriteError_);
    } else {
      bool existed = tfCard.exists(path);
      if (existed) {
        File check = tfCard.open(path, FILE_READ);
        uint32_t sz = check ? static_cast<uint32_t>(check.size()) : 0;
        if (check) check.close();
        if (sz > kHistoryMaxFileBytes - static_cast<uint32_t>(lineLen)) {
          currentLogBytes_ = sz;
          strlcpy(lastWriteError_, "当天日志已达 1MB 上限，请下载归档", sizeof(lastWriteError_));
          return false;
        }
      }
      File f = tfCard.open(path, existed ? FILE_APPEND : FILE_WRITE);
      if (!f) {
        const char* diagErr = tfCard.diagnostic().lastWriteError;
        strlcpy(lastWriteError_, diagErr[0] ? diagErr : "打开日志失败", sizeof(lastWriteError_));
      } else {
        bool headerOk = true;
        if (!existed) {
          String hdrLine = String(kHistoryCsvHeader) + "\r\n";
          headerOk = (f.print(hdrLine) == hdrLine.length());
        }
        size_t written = headerOk ? f.write(reinterpret_cast<const uint8_t*>(line), lineLen) : 0;
        f.flush();
        currentLogBytes_ = static_cast<uint32_t>(f.size());
        f.close();
        if (headerOk && written == static_cast<size_t>(lineLen) && !tfCard.isWriteFaulted()) {
          ok = true;
          lastWriteEpoch_ = sample.epoch;
          lastWriteError_[0] = '\0';
        } else {
          const char* diagErr = tfCard.diagnostic().lastWriteError;
          strlcpy(lastWriteError_, diagErr[0] ? diagErr : "写入日志失败", sizeof(lastWriteError_));
        }
      }
    }
  }

  if (!ok && tfCard.isWriteFaulted()) {
    writeEnabled_ = false;
    persistConfig();
  }
  return ok;
}

void HistoryService::sendRamJson(WebServer& server) const {
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/json; charset=utf-8", "[");
  size_t count = ring_.size();
  for (size_t i = 0; i < count; ++i) {
    const HistorySample& s = ring_.at(i);
    char timeBuf[24];
    formatLocalTime(s.epoch, timeBuf);
    StaticJsonDocument<256> doc;
    doc["time"] = timeBuf;
    if (isfinite(s.indoorC)) doc["indoorC"] = s.indoorC;
    else doc["indoorC"] = nullptr;
    if (isfinite(s.indoorHum)) doc["indoorHum"] = s.indoorHum;
    else doc["indoorHum"] = nullptr;
    if (isfinite(s.outdoorC)) doc["outdoorC"] = s.outdoorC;
    else doc["outdoorC"] = nullptr;
    if (isfinite(s.outdoorHum)) doc["outdoorHum"] = s.outdoorHum;
    else doc["outdoorHum"] = nullptr;
    if (isfinite(s.pressureKpa)) doc["pressureKpa"] = s.pressureKpa;
    else doc["pressureKpa"] = nullptr;
    String json;
    serializeJson(doc, json);
    server.sendContent(i > 0 ? String(",") + json : json);
    if ((i & 15U) == 15U) yield();
  }
  server.sendContent("]");
  server.sendContent("");
}

void HistoryService::sendFilesJson(WebServer& server) const {
  if (!tfCard.diagnostic().mounted) {
    server.send(200, "application/json; charset=utf-8", "{\"mounted\":false,\"files\":[]}");
    return;
  }
  TfCardDriver::ScopedReadLock lock(tfCard, 5000);
  if (!lock.locked()) {
    server.send(503, "application/json; charset=utf-8", "{\"error\":\"tf_busy\"}");
    return;
  }

  DynamicJsonDocument doc(3072);
  doc["mounted"] = true;
  JsonArray files = doc.createNestedArray("files");
  size_t added = 0;

  auto scanDir = [&](const char* dirPath, const char* prefix, const char* sourceTag) {
    if (added >= kHistoryMaxListedFiles || !tfCard.exists(dirPath)) {
      return;
    }
    File dir = tfCard.open(dirPath, FILE_READ);
    if (!dir || !dir.isDirectory()) {
      if (dir) dir.close();
      return;
    }
    File entry = dir.openNextFile();
    while (entry && added < kHistoryMaxListedFiles) {
      if (!entry.isDirectory()) {
        String rawName = entry.name();
        int slash = rawName.lastIndexOf('/');
        String baseName = slash >= 0 ? rawName.substring(slash + 1) : rawName;
        String relPath = prefix[0] ? String(prefix) + "/" + baseName : baseName;
        char normalized[128];
        bool isV2 = false;
        if (validateHistoryCsvPath(relPath.c_str(), normalized, sizeof(normalized), isV2)) {
          JsonObject item = files.createNestedObject();
          item["path"] = relPath;
          item["name"] = baseName;
          item["sizeBytes"] = static_cast<uint32_t>(entry.size());
          item["source"] = sourceTag;
          ++added;
        }
      }
      entry.close();
      entry = dir.openNextFile();
      yield();
    }
    if (entry) entry.close();
    dir.close();
  };

  // 先列本机受控目录，再列根目录旧 CSV 文件（如 2025v.csv / t.csv / w.csv）
  scanDir(kHistoryDirPath, "clock_v2", "v2");
  scanDir("/", "", "legacy");

  String body;
  serializeJson(doc, body);
  server.send(200, "application/json; charset=utf-8", body);
}

/**
 * 功能：直接按文件名分段读卡，不受目录列表条数限制。按字节传输，跨段的中文和半行由网页拼接。
 * 参数：server 为当前请求，rawPath 是相对路径，rawOffset 是十进制字节偏移。
 * 用法：GET /api/history/chunk?path=clock_v2/day_20261222.csv&offset=0，按 X-Next-Offset 续读至 0。
 */
void HistoryService::sendCsvChunk(WebServer& server, const String& rawPath, const String& rawOffset) const {
  char absPath[32];
  bool isV2 = false;
  if (rawPath.length() != strlen(rawPath.c_str()) || !isHistoryChunkPath(rawPath.c_str()) ||
      !validateHistoryCsvPath(rawPath.c_str(), absPath, sizeof(absPath), isV2)) {
    server.send(400, "application/json", "{\"error\":\"invalid_csv_path\"}");
    return;
  }
  uint32_t offset = 0;
  if (!rawOffset.length() || rawOffset.length() > 10) {
    server.send(400, "application/json", "{\"error\":\"invalid_offset\"}");
    return;
  }
  for (size_t i = 0; i < rawOffset.length(); ++i) {
    const char c = rawOffset[i];
    if (c < '0' || c > '9' || offset > (UINT32_MAX - (c - '0')) / 10U) {
      server.send(400, "application/json", "{\"error\":\"invalid_offset\"}");
      return;
    }
    offset = offset * 10U + (c - '0');
  }
  if (!tfCard.diagnostic().mounted) {
    server.send(503, "application/json", "{\"error\":\"tf_not_mounted\"}");
    return;
  }
  TfCardDriver::ScopedReadLock lock(tfCard, 2000);
  if (!lock.locked()) {
    server.send(503, "application/json", "{\"error\":\"tf_busy\"}");
    return;
  }
  if (!tfCard.exists(absPath)) {
    server.send(404, "application/json", "{\"error\":\"file_not_found\"}");
    return;
  }
  File file = tfCard.open(absPath, FILE_READ);
  if (!file || file.isDirectory()) {
    server.send(503, "application/json", "{\"error\":\"tf_read_failed\"}");
    return;
  }
  const uint32_t total = file.size();
  if (offset > total) {
    server.send(400, "application/json", "{\"error\":\"invalid_offset\"}");
    return;
  }
  if (offset < total && !file.seek(offset)) {
    server.send(503, "application/json", "{\"error\":\"tf_read_failed\"}");
    return;
  }
  uint32_t remaining = std::min(total - offset, kHistoryChunkBytes);
  // 日志仍在追加，必须现读；只读旧文件允许浏览器在切换日期时短暂复用相同分块。
  server.sendHeader("Cache-Control", rawPath.startsWith("clock_v2/day_") ? "no-store" : "private, max-age=300");
  server.sendHeader("X-Next-Offset", String(offset + remaining < total ? offset + remaining : 0U));
  server.setContentLength(remaining);
  server.send(200, "application/octet-stream", "");
  // 不在堆上保留整块；已发响应头后遇到短读只能断开，让浏览器按 Content-Length 识别失败。
  uint8_t buffer[512];
  auto client = server.client();
  while (remaining) {
    const size_t count = std::min<size_t>(remaining, sizeof(buffer));
    if (file.read(buffer, count) != count || client.write(buffer, count) != count) {
      client.stop();
      return;
    }
    remaining -= count;
    yield();
  }
}

void HistoryService::sendCsvPreview(WebServer& server,
                                    const String& rawPath,
                                    const String& beginDate,
                                    const String& endDate) const {
  char absPath[128];
  bool isV2 = false;
  if (!validateHistoryCsvPath(rawPath.c_str(), absPath, sizeof(absPath), isV2)) {
    server.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_csv_path\"}");
    return;
  }
  if (!isValidDateParam(beginDate.c_str()) || !isValidDateParam(endDate.c_str()) ||
      (beginDate.length() > 0 && endDate.length() > 0 && beginDate > endDate)) {
    server.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_date_range\"}");
    return;
  }
  if (!tfCard.diagnostic().mounted) {
    server.send(404, "application/json; charset=utf-8", "{\"error\":\"tf_not_mounted\"}");
    return;
  }

  TfCardDriver::ScopedReadLock lock(tfCard, 5000);
  if (!lock.locked()) {
    server.send(503, "application/json; charset=utf-8", "{\"error\":\"tf_busy\"}");
    return;
  }
  if (!tfCard.exists(absPath)) {
    server.send(404, "application/json; charset=utf-8", "{\"error\":\"file_not_found\"}");
    return;
  }
  File file = tfCard.open(absPath, FILE_READ);
  if (!file || file.isDirectory()) {
    if (file) file.close();
    server.send(404, "application/json; charset=utf-8", "{\"error\":\"file_not_found\"}");
    return;
  }

  uint32_t totalBytes = static_cast<uint32_t>(file.size());
  bool tailTruncated = totalBytes > kHistoryPreviewTailBytes;
  char lineBuf[256];
  char headerBuf[256];
  headerBuf[0] = '\0';
  bool hasHeader = false;
  uint32_t dataStart = 0;
  bool gotAny = false;

  if (readLineBounded(file, lineBuf, sizeof(lineBuf), gotAny) && gotAny) {
    if (looksLikeHeaderLine(lineBuf)) {
      strlcpy(headerBuf, lineBuf, sizeof(headerBuf));
      hasHeader = true;
      dataStart = static_cast<uint32_t>(file.position());
    }
  }

  if (tailTruncated) {
    uint32_t seekPos = totalBytes - kHistoryPreviewTailBytes;
    if (seekPos > dataStart) {
      file.seek(seekPos);
      // 丢弃从字节偏移处截断产生的首条残缺行
      readLineBounded(file, lineBuf, sizeof(lineBuf), gotAny);
      dataStart = static_cast<uint32_t>(file.position());
    } else {
      file.seek(dataStart);
      tailTruncated = false;
    }
  } else {
    file.seek(dataStart);
  }

  // 两遍扫描末尾 64 KB 窗口：零大堆分配即可准确截取最后 kHistoryMaxPreviewRows 条匹配记录
  size_t matched = 0;
  size_t iter = 0;
  while (readLineBounded(file, lineBuf, sizeof(lineBuf), gotAny) && gotAny) {
    if (lineBuf[0] != '\0' && matchesDateFilter(lineBuf, beginDate.c_str(), endDate.c_str())) {
      ++matched;
    }
    if ((++iter & 15U) == 0) yield();
  }

  bool rowsTruncated = matched > kHistoryMaxPreviewRows;
  size_t skip = rowsTruncated ? matched - kHistoryMaxPreviewRows : 0;

  server.sendHeader("X-History-Total-Bytes", String(totalBytes));
  server.sendHeader("X-History-Truncated", (tailTruncated || rowsTruncated) ? "1" : "0");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/plain; charset=utf-8", "");
  if (hasHeader) {
    server.sendContent(String(headerBuf) + "\n");
  }

  file.seek(dataStart);
  size_t seen = 0;
  size_t sent = 0;
  iter = 0;
  while (readLineBounded(file, lineBuf, sizeof(lineBuf), gotAny) && gotAny &&
         sent < kHistoryMaxPreviewRows) {
    if (lineBuf[0] != '\0' && matchesDateFilter(lineBuf, beginDate.c_str(), endDate.c_str())) {
      if (seen >= skip) {
        server.sendContent(String(lineBuf) + "\n");
        ++sent;
      }
      ++seen;
    }
    if ((++iter & 15U) == 0) yield();
  }
  file.close();
  server.sendContent("");
}

void HistoryService::sendCsvDownload(WebServer& server, const String& rawPath) const {
  char absPath[128];
  bool isV2 = false;
  if (!validateHistoryCsvPath(rawPath.c_str(), absPath, sizeof(absPath), isV2)) {
    server.send(400, "application/json; charset=utf-8", "{\"error\":\"invalid_csv_path\"}");
    return;
  }
  if (!tfCard.diagnostic().mounted) {
    server.send(404, "application/json; charset=utf-8", "{\"error\":\"tf_not_mounted\"}");
    return;
  }

  TfCardDriver::ScopedReadLock lock(tfCard, 5000);
  if (!lock.locked()) {
    server.send(503, "application/json; charset=utf-8", "{\"error\":\"tf_busy\"}");
    return;
  }
  if (!tfCard.exists(absPath)) {
    server.send(404, "application/json; charset=utf-8", "{\"error\":\"file_not_found\"}");
    return;
  }
  File file = tfCard.open(absPath, FILE_READ);
  if (!file || file.isDirectory()) {
    if (file) file.close();
    server.send(404, "application/json; charset=utf-8", "{\"error\":\"file_not_found\"}");
    return;
  }

  int slash = rawPath.lastIndexOf('/');
  String baseName = slash >= 0 ? rawPath.substring(slash + 1) : rawPath;
  uint32_t totalBytes = static_cast<uint32_t>(file.size());

  server.sendHeader("Content-Disposition", String("attachment; filename=\"") + baseName + "\"");
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(totalBytes);
  server.send(200, "text/csv; charset=utf-8", "");

  WiFiClient client = server.client();
  uint8_t buf[1024];
  while (file.available() && client.connected()) {
    size_t got = file.read(buf, sizeof(buf));
    if (got == 0) {
      break;
    }
    client.write(buf, got);
    yield();
  }
  file.close();
}

}  // namespace storage

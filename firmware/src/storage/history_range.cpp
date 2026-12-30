#include "storage/history_service.h"
#include "hardware/tf_card_driver.h"
#include <ArduinoJson.h>
#include <algorithm>
#include "history_file.h"
#include <time.h>

namespace storage {
namespace {
// WebServer 在主循环内串行执行；共享一个有界数据区，不给每个浏览器分配独立文件句柄。
constexpr size_t kLimit = 8192 / sizeof(HistoryRecord);
HistoryRecord records[kLimit];

/** 只接受定长十进制日期或点分的游标字段，禁止符号、空段和溢出。
 * 例：numbers(server.arg("cursor"), parts, 8)，parts 由调用方提供。 */
bool numbers(const String& text, uint32_t* parts, size_t count) {
  size_t i = 0;
  for (size_t n = 0; n < count; ++n) {
    uint32_t value = 0;
    size_t start = i;
    while (i < text.length() && text[i] != '.') {
      unsigned d = text[i++] - '0';
      if (d > 9 || value > (UINT32_MAX - d) / 10) return false;
      value = value * 10 + d;
    }
    if (i == start || i - start > 10 || (i - start > 1 && text[start] == '0')) return false;
    parts[n] = value;
    if (n + 1 < count) ++i;
  }
  return i == text.length();
}

// 日期不走本机 mktime，避免未联网时 TZ 尚未初始化以及非法 2 月日期被自动归一化。
bool parseDay(const String& text, uint32_t& date, uint32_t& day) {
  if (text.length() != 8 || !numbers(text, &date, 1)) return false;
  int year = date / 10000, month = date / 100 % 100, d = date % 100;
  if (year < 1970 || year > 2037 || month < 1 || month > 12) return false;
  const int lengths[] = {31, 28 + (year % 4 == 0), 31,30,31,30,31,31,30,31,30,31};
  if (d < 1 || d > lengths[month-1]) return false;
  day = (year - 1970) * 365 + (year - 1969) / 4 + d - 1;
  for (int m = 1; m < month; ++m) day += lengths[m-1];
  return true;
}

uint32_t calendarDate(uint32_t day) {
  time_t stamp = day * 86400UL;
  struct tm t;
  gmtime_r(&stamp, &t);
  return (t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday;
}

/** 连续条号合并成一段，RAM 缺口和时间回拨必须拆段。例：packet.segment("tf", date, slot, count)。 */
struct Packet {
  String segments = "[";
  size_t used = 0;
  const char* error = "";
  bool allocationFailed = false;
  void segment(const char* source, uint32_t date, uint32_t slot, size_t count) {
    if (!count) return;
    char part[56];
    snprintf(part, sizeof(part), "%s[\"%s\",%u,%u,%u]", segments.length() == 1 ? "" : ",", source,
             unsigned(date), unsigned(slot), unsigned(count));
    if (!segments.concat(part)) allocationFailed = true;
  }

  void memory(HistoryRing& ring, uint32_t first, uint32_t last, bool mounted, uint32_t since, bool delta) {
    const char* source = "";
    uint32_t previous = 0, start = 0, count = 0;
    for (uint32_t i = 0; i < ring.size(); ++i) {
      const auto& item = ring.at(i);
      uint32_t day = historyDay(recordEpoch(item.record));
      if (day < first || day > last) continue;
      bool saved = mounted && item.slot < kUncertain;
      if (saved && (!delta || item.seq <= since)) continue;
      if (mounted && item.slot != kRamOnly && !saved) error = "write_unconfirmed";
      uint32_t index = saved ? item.slot : item.seq;
      if (previous != day || (*source == 't') != saved || index != start + count) {
        segment(source, calendarDate(previous), start, count);
        source = saved ? "tf" : "ram";
        previous = day;
        count = 0;
        start = index;
      }
      records[used++] = item.record;
      ++count;
    }
    segment(source, calendarDate(previous), start, count);
  }
};

/** 锁内只读一个日文件，从末扇区向前填充，最终按日内条号升序返回。
 * remaining 是快照尚未发送的前缀长度，kNewDay 表示首次访问；返回 HTTP 状态码。 */
int readDay(Packet& packet, HistoryRing& ring, uint32_t snapshot, uint32_t day,
            uint32_t& remaining, const char* path, uint32_t started) {
  FIL& file = historyFile();
  FRESULT result = f_open(&file, path, FA_READ);
  if (result == FR_NO_FILE || result == FR_NO_PATH) {
    if (remaining != kNewDay) return 409;
    remaining = 0;
    return 200;
  }
  if (result != FR_OK) return 503;
  uint32_t size = f_size(&file);
  uint32_t limit = size / 16;
  if (size % 16) packet.error = "partial_tail";
  int status = size > kHistoryMaxFileBytes ? 422 : 200;
  limit = snapshotLimit(ring, snapshot, day, limit);
  if (limit > size / 16) status = 409;
  if (remaining == kNewDay) remaining = limit;
  if (remaining > limit) status = 409;
  size_t base = packet.used;
  while (status == 200 && remaining && packet.used < kLimit) {
    size_t count = sectorRecords(remaining, kLimit - packet.used);
    uint32_t offset = (remaining - count) * 16;
    UINT got = 0;
    HistoryRecord* dest = records + packet.used;
    if (f_lseek(&file, offset) != FR_OK || f_tell(&file) != offset ||
        f_read(&file, dest, count * 16, &got) != FR_OK || got != count * 16) {
      status = 503;
      break;
    }
    for (size_t i = 0; i < count; ++i) {
      if (!validRecord(dest[i]) || historyDay(recordEpoch(dest[i])) != day) packet.error = "corrupt_record";
    }
    std::reverse(dest, dest + count);
    remaining -= count;
    packet.used += count;
    if (millis() - started >= 100) break;
  }
  if (f_close(&file) != FR_OK) return 503;
  std::reverse(records + base, records + packet.used);
  packet.segment("tf", calendarDate(day), remaining, packet.used - base);
  return status;
}

/** 读锁内调用 reconcileWrite(item, path)，path 是该样本对应的日文件。
 * 短写后原位置可能被后续采样复用，不应让旧样本一直阻断查询；介质读错则留待下次核对。 */
void reconcileWrite(HistorySample& item, const char* path) {
  FIL& file = historyFile();
  const FRESULT result = f_open(&file, path, FA_READ);
  if (result == FR_NO_FILE || result == FR_NO_PATH) item.slot = kRamOnly;
  if (result != FR_OK) return;
  const uint32_t bytes = f_size(&file);
  const uint32_t offset = (item.slot & ~kUncertain) * sizeof(HistoryRecord);
  HistoryRecord stored;
  UINT got = 0;
  const bool read = bytes >= offset + sizeof(stored) && f_lseek(&file, offset) == FR_OK &&
                    f_tell(&file) == offset && f_read(&file, &stored, sizeof(stored), &got) == FR_OK &&
                    got == sizeof(stored);
  item.slot = recoveredSlot(item.slot, item.record, f_close(&file) == FR_OK, bytes, read ? &stored : nullptr);
}
}  // namespace

/** GET /api/history/range?begin=20260101&end=20260107；cursor 续包，version 刷新。
 * 不在设备上保存浏览器会话，重放或第二个浏览器均不会改变别人的偏移。 */
void HistoryService::sendRange(WebServer& server) {
  auto reject = [&](int code, const char* reason) {
    server.send(code, "application/json", String("{\"error\":\"") + reason + "\"}");
  };
  uint32_t begin, end, first, last;
  bool resume = server.hasArg("cursor"), refresh = server.hasArg("version");
  if (server.args() != 2 + resume + refresh || (resume && refresh) ||
      !parseDay(server.arg("begin"), begin, first) || !parseDay(server.arg("end"), end, last) ||
      first > last || last - first >= 31) return reject(400, "invalid_range");
  const auto info = status();
  const uint32_t mount = tfCard.generation(), current = ring_.sequence();
  uint32_t fields[8] = {}, day = last, remaining = kNewDay, snapshot = current;
  const char* mode = "full";
  if (resume || refresh) {
    if (!numbers(server.arg(resume ? "cursor" : "version"), fields, resume ? 8 : 6) ||
        fields[0] != begin || fields[1] != end) return reject(400, "invalid_version");
    bool valid = fields[2] == boot_ && fields[3] == structure_ && fields[5] == mount &&
                 fields[4] <= current && current - fields[4] <= ring_.size();
    if (resume) {
      if (!valid) return reject(409, "snapshot_expired");
      snapshot = fields[4];
      day = fields[6];
      remaining = fields[7];
      if (day < first || day > last || !remaining || remaining > kNewDay ||
          (day == last && remaining == kNewDay)) return reject(400, "invalid_cursor");
    } else if (valid) mode = fields[4] == current ? "same" : "delta";
  }
  char version[84];
  snprintf(version, sizeof(version), "%u.%u.%u.%u.%u.%u", unsigned(begin), unsigned(end), unsigned(boot_),
           unsigned(structure_), unsigned(snapshot), unsigned(mount));
  Packet packet;
  int code = 200;
  bool more = false;
  if (*mode == 'f' && info.tfMounted) {
    TfCardDriver::ScopedReadLock lock(tfCard, 30);
    if (!lock.locked()) code = 423;
    else {
      const uint32_t started = millis();
      char path[40] = {tfCard.volume(), ':'};
      unsigned visits = 0;
      if (!resume) {
        for (uint32_t i = 0; i < ring_.size(); ++i) {
          auto& item = ring_.at(i);
          uint32_t when = historyDay(recordEpoch(item.record));
          if (item.slot == kRamOnly || item.slot < kUncertain || when < first || when > last) continue;
          if (visits >= 3 || millis() - started >= 100) break;
          formatDailyPath(when, path + 2, sizeof(path) - 2);
          reconcileWrite(item, path);
          ++visits;
        }
        packet.memory(ring_, first, last, true, 0, false);
      }
      more = true;
      while (visits++ < 4 && packet.used < kLimit) {
        formatDailyPath(day, path + 2, sizeof(path) - 2);
        code = readDay(packet, ring_, snapshot, day, remaining, path, started);
        if (code != 200 || remaining) break;
        if (day == first) {
          more = false;
          break;
        }
        --day;
        remaining = kNewDay;
        if (millis() - started >= 100) break;
      }
    }
  } else if (*mode != 's') {
    packet.memory(ring_, first, last, info.tfMounted, fields[4], *mode == 'd');
  }
  if (code == 423) return reject(503, "tf_busy");
  if (code != 200) return reject(code, code == 409 ? "snapshot_expired" : "tf_read_failed");
  if (packet.allocationFailed || !packet.segments.concat(']')) return reject(503, "memory");
  StaticJsonDocument<768> meta;
  meta["version"] = version;
  meta["mode"] = mode;
  meta["segments"] = serialized(packet.segments.c_str());
  meta["error"] = packet.error;
  if (more) meta["next"] = String(version) + "." + day + "." + remaining;
  else meta["next"] = nullptr;
  if (!resume) {
    auto s = meta.createNestedObject("status");
    s["intervalSec"] = info.intervalSec;
    s["writeEnabled"] = info.writeEnabled;
    s["writeFaulted"] = info.writeFaulted;
    s["lastWriteError"] = info.lastWriteError;
    s["tfMounted"] = info.tfMounted;
  }
  String json;
  const size_t length = measureJson(meta);
  if (meta.overflowed() || !json.reserve(length) || serializeJson(meta, json) != length) return reject(503, "memory");
  const uint8_t prefix[] = {uint8_t(length), uint8_t(length >> 8)};
  const size_t bytes = packet.used * 16;
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(2 + length + bytes);
  server.send(200, "application/octet-stream", "");
  auto client = server.client();
  if (client.write(prefix, 2) != 2 || client.write(reinterpret_cast<const uint8_t*>(json.c_str()), length) != length ||
      (bytes && client.write(reinterpret_cast<const uint8_t*>(records), bytes) != bytes)) client.stop();
}
}  // namespace storage

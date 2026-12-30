#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>

namespace storage {
constexpr uint32_t kHistoryMaxFileBytes = 1048576;
constexpr size_t kHistoryRamCapacity = 144;
constexpr uint32_t kHistoryDefaultIntervalSec = 600;
constexpr uint32_t kHistoryMinIntervalSec = 60;
constexpr uint32_t kHistoryMaxIntervalSec = 86400;
constexpr const char* kHistoryDirPath = "/hist3";
constexpr const char* kHistoryProbePath = "/hist3/probe.tmp";
constexpr const char* kHistoryProbePayload = "HIST3_WRITE_TEST\n";
constexpr uint32_t kRamOnly = UINT32_MAX;
constexpr uint32_t kUncertain = 1UL << 30;
constexpr uint32_t kNewDay = kHistoryMaxFileBytes / 16 + 1;
struct HistoryRecord { uint8_t bytes[16]; };
static_assert(sizeof(HistoryRecord) == 16, "wire size");

// 固件默认 C++11；离线 C++14 可在编译期拿同一实现对照独立黄金字节。
#if __cplusplus >= 201402L
#define HISTORY_CONST constexpr
#else
#define HISTORY_CONST inline
#endif

/** 量化前先判断范围，避免 NaN 或过大值转整数后变成有效数据。
 * value 是传感器原始读数，scale 为单位倍率；例如 quantize(-1.25f, 10) 返回 -13。 */
HISTORY_CONST int16_t quantize(float value, int scale) {
  if (!__builtin_isfinite(value)) return INT16_MIN;
  float n = value * scale;
  return n > -32767.5f && n < 32767.5f ? int16_t(n < 0 ? n - .5f : n + .5f) : INT16_MIN;
}

/** 校验记录前十四字节，不依赖编译器的结构体填充。例：recordCrc(record)。 */
HISTORY_CONST uint16_t recordCrc(const HistoryRecord& record) {
  uint16_t crc = 0xffff;
  for (unsigned i = 0; i < 14; ++i) {
    crc ^= uint16_t(record.bytes[i]) << 8;
    for (int bit = 0; bit < 8; ++bit) crc = (crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0);
  }
  return crc;
}

/** epoch 为 UTC 秒，温湿度按室内、室外成对传入，最后为 kPa；缺测传 NAN。
 * 例如 encodeRecord(now, 20, 50, NAN, NAN, 101.32f)，内存和文件共用返回的字节。 */
HISTORY_CONST HistoryRecord encodeRecord(uint32_t epoch, float inC, float inH, float outC, float outH, float pressure) {
  HistoryRecord r = {};
  for (unsigned i = 0; i < 4; ++i) r.bytes[i] = epoch >> (8 * i);
  const float values[] = {inC, inH, outC, outH, pressure};
  for (unsigned i = 0; i < 5; ++i) {
    float v = values[i];
    if (!__builtin_isfinite(v) || ((i == 1 || i == 3) && (v < 0 || v > 100)) || (i == 4 && v <= 0)) v = NAN;
    uint16_t n = quantize(v, i == 4 ? 100 : 10);
    r.bytes[4 + 2*i] = n;
    r.bytes[5 + 2*i] = n >> 8;
  }
  uint16_t crc = recordCrc(r);
  r.bytes[14] = crc;
  r.bytes[15] = crc >> 8;
  return r;
}

HISTORY_CONST bool hasReading(const HistoryRecord& r) {
  for (int i = 4; i < 14; i += 2) if (r.bytes[i] || r.bytes[i+1] != 128) return true;
  return false;
}
HISTORY_CONST bool validRecord(const HistoryRecord& r) {
  return hasReading(r) && recordCrc(r) == (r.bytes[14] | r.bytes[15] << 8);
}
HISTORY_CONST uint32_t recordEpoch(const HistoryRecord& r) {
  return r.bytes[0] | uint32_t(r.bytes[1]) << 8 | uint32_t(r.bytes[2]) << 16 | uint32_t(r.bytes[3]) << 24;
}

/** pending 是待核对的日内槽位，expected 是环内原样本，bytes 为文件长度，stored 仅在完整读回时提供。
 * 例如 recoveredSlot(pending, r, true, 0, nullptr) 表示文件确定不存在。关闭失败时 reliable 为假，
 * 不能把暂时无法核对的记录同时当作 RAM 和 TF 数据返回。 */
HISTORY_CONST uint32_t recoveredSlot(uint32_t pending, const HistoryRecord& expected, bool reliable,
                                     uint32_t bytes, const HistoryRecord* stored) {
  if (!reliable) return pending;
  const uint32_t slot = pending & ~kUncertain;
  if (bytes / sizeof(HistoryRecord) <= slot) return kRamOnly;
  if (!stored) return pending;
  for (size_t i = 0; i < sizeof(HistoryRecord); ++i) {
    if (stored->bytes[i] != expected.bytes[i]) return kRamOnly;
  }
  return slot;
}

// UTC+8 日序号不受浏览器时区、系统 TZ 初始化顺序影响。例：historyDay(recordEpoch(r))。
constexpr uint32_t historyDay(uint32_t epoch) { return (uint64_t(epoch) + 28800) / 86400; }
struct HistorySample {
  HistoryRecord record;
  uint32_t seq;
  uint32_t slot;  // 日内零基位置；未确认写入在位置上设置 kUncertain，纯内存用 kRamOnly。
};

/** 只在主循环追加，seq 从 1 开始。例：ring.push(record) 的返回值用于登记写入位置。 */
class HistoryRing {
 public:
  HISTORY_CONST HistorySample& push(const HistoryRecord& record) {
    HistorySample& item = items_[seq_ % kHistoryRamCapacity];
    item = {record, ++seq_, kRamOnly};
    return item;
  }
  constexpr uint32_t sequence() const { return seq_; }
  constexpr uint32_t size() const { return seq_ < kHistoryRamCapacity ? seq_ : kHistoryRamCapacity; }
  HISTORY_CONST HistorySample& at(uint32_t index) { return items_[(seq_ - size() + index) % kHistoryRamCapacity]; }
 private:
  HistorySample items_[kHistoryRamCapacity] = {};
  uint32_t seq_ = 0;
};

/** 每次只读末端一个扇区，不跨越包容量。例：sectorRecords(144, 512) 返回 16。 */
constexpr size_t sectorRecords(uint32_t remaining, size_t capacity) {
  return !remaining ? 0 : ((remaining - 1) % 32 + 1 < capacity ? (remaining - 1) % 32 + 1 : capacity);
}

/** 在 ring 内寻找快照之后该日的第一笔落盘位置；例如 snapshotLimit(ring, 42, day, total)。
 * 只按序号判断先后，即使 NTP 回拨到更早的日期也不混入本次查询。 */
HISTORY_CONST uint32_t snapshotLimit(HistoryRing& ring, uint32_t snapshot, uint32_t day, uint32_t total) {
  for (uint32_t i = 0; i < ring.size(); ++i) {
    const auto& item = ring.at(i);
    if (item.seq > snapshot && item.slot < kUncertain && historyDay(recordEpoch(item.record)) == day) return item.slot;
  }
  return total;
}
#undef HISTORY_CONST
}  // namespace storage

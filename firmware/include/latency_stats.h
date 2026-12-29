#pragma once
#include <stdint.h>

namespace latency {
enum Kind : uint8_t { Loop, Gap, Http, Read, Write, Lock, Full, Partial, Wait, Occupied, Count };
constexpr unsigned capacity = 16;
constexpr unsigned thresholdUs = 100000;
struct Row {
  uint64_t count, total, last, peak;
  constexpr uint64_t average() const { return count ? total / count : 0; }
};
struct Event {
  Kind kind;
  uint64_t duration, at;
  const char* category;
};
struct Stats {
  uint64_t timeouts, disconnects;
  Row rows[Count];
  Event events[capacity];
  unsigned next, used;

  // duration 为微秒，at 为开机后的毫秒；category 只能引用固定文案，不能保存请求字符串。
  // 例如 add(Read, 120000, 8000) 表示开机第 8 秒结束的一次慢读。
#if __cplusplus >= 201402L
  constexpr
#endif
  void add(Kind kind, uint64_t duration, uint64_t at, const char* category = "") {
    Row& row = rows[kind];
    ++row.count;
    row.total += duration;
    row.last = duration;
    if (duration > row.peak) row.peak = duration;
    if (duration < thresholdUs) return;
    events[next] = {kind, duration, at, category};
    next = (next + 1) % capacity;
    if (used < capacity) ++used;
  }
  // 从新到旧取样，调用方只遍历 [0, used)，recent(0) 是最后结束的事件。
  constexpr const Event& recent(unsigned index) const {
    return events[(next + capacity - 1 - index) % capacity];
  }
};
}

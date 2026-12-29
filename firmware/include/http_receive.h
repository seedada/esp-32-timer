#pragma once
#include <stdint.h>

namespace clock_http {
// 固件使用 C++11；离线测试用 C++14 在编译期执行相同的状态转换。
#if __cplusplus >= 201402L
#define CLOCK_CONSTEXPR14 constexpr
#else
#define CLOCK_CONSTEXPR14
#endif

// now 为 millis()。每次成功读取后 progress(now)，只重置空闲时间，
// 不能让每秒一个字节的连接一直占住主循环。无符号差值允许跨过计时回绕。
struct Deadline {
  uint32_t start, last, idle = 1500, total = 10000;
  explicit constexpr Deadline(uint32_t now) : start(now), last(now) {}
  // bytes 含表单边界，如 otaBody(768)。只延长升级正文，不重置请求起点，避免慢连接长期阻塞主循环。
  CLOCK_CONSTEXPR14 void otaBody(uint32_t bytes) {
    idle = 4500;
    total = bytes > 12288 ? 24000 : 12000 + ((bytes + 1023) / 1024) * 1000;
  }
  constexpr bool expired(uint32_t now) const {
    return now - last >= idle || now - start >= total;
  }
  CLOCK_CONSTEXPR14 void progress(uint32_t now) { last = now; }
};

// 例如 readByte(client, deadline, clock) 在半断开时返回 -1，沿用 SDK 的上传中止路径。
// 时钟提供毫秒 now() 和 pause()，测试时无需真实等待或网络。
template<class Client, class Clock>
CLOCK_CONSTEXPR14 int readByte(Client& client, Deadline& deadline, Clock& clock) {
  while (!deadline.expired(clock.now())) {
    const int value = client.read();
    if (value >= 0) {
      deadline.progress(clock.now());
      return value;
    }
    if (!client.connected()) break;
    clock.pause();
  }
  return -1;
}

// 参数均为开机微秒数。accept(100) 后跨轮询保存起点，firstByte(450) 后等待固定为 350。
struct ClientSpan {
  uint64_t started, first;
  bool seen;
  CLOCK_CONSTEXPR14 void accept(uint64_t now) { started = now; seen = false; }
  CLOCK_CONSTEXPR14 void firstByte(uint64_t now) { first = now; seen = true; }
  constexpr uint64_t wait(uint64_t now) const { return (seen ? first : now) - started; }
  constexpr uint64_t occupied(uint64_t now) const { return now - started; }
};
#undef CLOCK_CONSTEXPR14
}

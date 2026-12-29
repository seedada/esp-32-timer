#pragma once
#ifdef CLOCK_LATENCY
#include "latency_stats.h"
#include <esp_timer.h>
class WebServer;
namespace latency {
void attach(WebServer& server);
void pollStart();
void pollEnd();
void record(Kind kind, uint64_t start, const char* category = "");
// 计时对象与操作同作用域，让读写出错时的提前返回也能留下耗时。用法：CLOCK_TIME(Read)。
struct Timer {
  Kind kind;
  uint64_t start;
  explicit Timer(Kind value) : kind(value), start(esp_timer_get_time()) {}
  ~Timer() { if (kind != Count) record(kind, start); }
};
}
#define CLOCK_TIME(kind) latency::Timer timing(latency::kind)
#else
#define CLOCK_TIME(kind) ((void)0)
#endif

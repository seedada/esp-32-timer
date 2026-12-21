#include <Arduino.h>
#include <esp_freertos_hooks.h>
#include "cpu_monitor.h"

namespace {
// 两个核只写各自的槽位。中断里不分配内存、不查任务列表，整秒才发布一次结果。
struct CoreWindow {
  TaskHandle_t idle;
  unsigned ticks;
  unsigned busy;
  unsigned percent = 101;
};
CoreWindow cores[2];

// 由每核的 FreeRTOS tick 调用，无参数；统计被中断的任务是否为空闲任务，不能精确归因中断耗时。
void IRAM_ATTR sampleTask() {
  auto& core = cores[xPortGetCoreID()];
  if (xTaskGetCurrentTaskHandle() != core.idle) ++core.busy;
  if (++core.ticks == configTICK_RATE_HZ) {
    __atomic_store_n(&core.percent, (100 * core.busy + core.ticks / 2) / core.ticks, __ATOMIC_RELAXED);
    core.ticks = core.busy = 0;
  }
}
}

void startCpuMonitor() {
  for (unsigned i = 0; i < 2; ++i) {
    cores[i].idle = xTaskGetIdleTaskHandleForCPU(i);
    if (!cores[i].idle || esp_register_freertos_tick_hook_for_cpu(sampleTask, i) != ESP_OK) {
      if (i) esp_deregister_freertos_tick_hook_for_cpu(sampleTask, 0);
      return;
    }
  }
}

int cpuLoadPercent() {
  const unsigned a = __atomic_load_n(&cores[0].percent, __ATOMIC_RELAXED);
  const unsigned b = __atomic_load_n(&cores[1].percent, __ATOMIC_RELAXED);
  return a > 100 || b > 100 ? -1 : int((a + b + 1) / 2);
}

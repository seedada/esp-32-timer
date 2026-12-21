#pragma once

// 调度器启动后仅注册一次，例如在 Web 服务 begin 中调用 startCpuMonitor()；无参数。
void startCpuMonitor();
// 最近完整一秒的双核平均忙碌率，无参数。示例：cpuLoadPercent() < 0 时返回 JSON null 而非虚假的零负载。
int cpuLoadPercent();

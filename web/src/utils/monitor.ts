import type { SystemInfo } from '../types/device';

/** 从同一帧系统状态提取双核负载、堆使用率和信号。例如 readings(info) 返回 [0, 75, -54]，null 表示折线应断开。 */
export function readings(info: SystemInfo) {
  const { cpuLoadPct: cpu, heapBytes: total, freeHeapBytes: free, wifiRssi: dbm } = info;
  return [
    cpu != null && cpu >= 0 && cpu <= 100 ? cpu : null,
    total && free >= 0 && free <= total ? Math.round(100 * (total - free) / total) : null,
    info.wifiConnected && dbm != null && dbm < 0 && dbm >= -127 ? dbm : null,
  ];
}

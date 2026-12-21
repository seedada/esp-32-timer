/**
 * 功能：定义管理后台与 ESP32 固件 GET /api/system/info 共享的设备状态数据契约。
 * 参数：可选诊断字段兼容 alpha.5 固件返回，避免旧/新响应字段变动导致类型报错。
 * 用法：import type { SystemInfo } from '../types/device';
 */
export interface DisplayHardwareState {
  ready: boolean;
  driver: string;
  width: number;
  height: number;
  rotation: number;
  backlightDuty: number;
  backlightMaxDuty: number;
}

export interface TfCardHardwareState {
  cardReady: boolean;
  mounted: boolean;
  stage: string;
  error: string;
  sectorCount: number;
  rawR7Hex: string;
  expectedCrcHex?: string;
  receivedCrcHex?: string;
  hasCsd?: boolean;
  csdHex?: string;
  csdCrc7Ok?: boolean;
  capacityMb?: number;
  readOnly?: boolean;
  writeEnabled?: boolean;
  lastProbeOk?: boolean;
  writeFaulted?: boolean;
  cmd59R1Hex?: string;
  sector0SigHex?: string;
  sector0ExpectedCrcHex?: string;
  sector0ReceivedCrcHex?: string;
  rootFileCount?: number;
  rootFilesSample?: string;
}

export interface SensorHardwareState {
  detected: boolean;
  model: string;
  i2cAddressHex: string;
  dhtPin?: number;
  dhtType?: 0 | 11 | 22;
  dhtStatus?: 'pending' | 'ok' | 'timeout' | 'checksum' | 'invalid' | 'inactive';
  scannedAddresses: string[];
  temperatureC: number | null;
  humidityPct: number | null;
  pressureKpa: number | null;
}

export interface StorageLayoutState {
  plan: string;
  flashBytes: number;
  littlefsReady: boolean;
  littlefsTotalBytes: number;
  littlefsUsedBytes: number;
}

export interface SystemInfo {
  firmwareVersion: string;
  buildTime: string;
  chipModel: string;
  uptimeSeconds: number;
  // 旧固件缺少采样字段；新固件预热或未连接路由器时返回 null。
  cpuLoadPct?: number | null;
  cpuMHz?: number;
  heapBytes?: number;
  wifiRssi?: number | null;
  freeHeapBytes: number;
  freeMaxAllocBytes?: number;
  wifiConnected: boolean;
  ipAddress: string;
  storage: StorageLayoutState;
  display: DisplayHardwareState;
  tfCard: TfCardHardwareState;
  sensor: SensorHardwareState;
}

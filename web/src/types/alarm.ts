/**
 * 功能：定义整点报时、5 组闹钟及蜂鸣器试响接口的数据结构。
 */
export type BuzzerPattern = 'boot_short' | 'hourly_chime' | 'alarm_double' | 'long_single';
export type RingReason = 'none' | 'chime' | 'alarm' | 'manual';

export interface AlarmItem {
  enabled: boolean;
  hour: number;
  minute: number;
  /** bit0=周一 .. bit6=周日；0 表示仅响一次 */
  daysMask: number;
}

export interface AlarmConfig {
  chimeEnabled: boolean;
  chimeStartHour: number;
  chimeEndHour: number;
  alarms: AlarmItem[];
}

export interface AlarmRuntime {
  timeSynced: boolean;
  localTime: string;
  ringing: boolean;
  reason: RingReason;
  pattern: string;
}

export interface AlarmConfigResponse {
  config: AlarmConfig;
  runtime: AlarmRuntime;
}

export interface BuzzerStatusResponse {
  enabled: boolean;
  active: boolean;
  pin: number;
  channel: number;
  freqHz: number;
  pattern: string;
  reason: RingReason;
  elapsedMs: number;
  totalMs: number;
}

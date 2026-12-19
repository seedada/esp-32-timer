/**
 * 功能：封装闹钟/整点报时配置与蜂鸣器试响/停音 API，支持 ?preview=1 电脑端模拟。
 */
import type {
  AlarmConfig,
  AlarmConfigResponse,
  BuzzerPattern,
  BuzzerStatusResponse,
} from '../types/alarm';

const MOCK_ALARM_STATE: AlarmConfigResponse = {
  config: {
    chimeEnabled: false,
    chimeStartHour: 8,
    chimeEndHour: 22,
    alarms: [
      { enabled: false, hour: 7, minute: 30, daysMask: 0x1f },
      { enabled: false, hour: 8, minute: 0, daysMask: 0 },
      { enabled: false, hour: 12, minute: 0, daysMask: 0 },
      { enabled: false, hour: 18, minute: 0, daysMask: 0 },
      { enabled: false, hour: 22, minute: 0, daysMask: 0 },
    ],
  },
  runtime: {
    timeSynced: true,
    localTime: '2026-12-19 16:00:00',
    ringing: false,
    reason: 'none',
    pattern: 'boot_short',
  },
};

let mockStopTimer: number | null = null;

function cloneMock(): AlarmConfigResponse {
  return {
    config: {
      ...MOCK_ALARM_STATE.config,
      alarms: MOCK_ALARM_STATE.config.alarms.map((a) => ({ ...a })),
    },
    runtime: { ...MOCK_ALARM_STATE.runtime },
  };
}

async function parseJson<T>(res: Response): Promise<T> {
  const data = (await res.json()) as T & { error?: string };
  if (!res.ok) {
    throw new Error(data.error || `HTTP ${res.status}`);
  }
  return data;
}

export async function loadAlarmConfig(isMock: boolean): Promise<AlarmConfigResponse> {
  if (isMock) return cloneMock();
  return parseJson<AlarmConfigResponse>(await fetch('/api/alarm/config', { cache: 'no-store' }));
}

export async function saveAlarmConfig(
  cfg: AlarmConfig,
  isMock: boolean,
): Promise<AlarmConfigResponse> {
  if (isMock) {
    MOCK_ALARM_STATE.config = {
      ...cfg,
      alarms: cfg.alarms.map((a) => ({ ...a })),
    };
    return cloneMock();
  }
  return parseJson<AlarmConfigResponse>(
    await fetch('/api/alarm/config', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(cfg),
    }),
  );
}

export async function loadBuzzerStatus(isMock: boolean): Promise<BuzzerStatusResponse> {
  if (isMock) {
    return {
      enabled: true,
      active: MOCK_ALARM_STATE.runtime.ringing,
      pin: 33,
      channel: 0,
      freqHz: 2700,
      pattern: MOCK_ALARM_STATE.runtime.pattern,
      reason: MOCK_ALARM_STATE.runtime.reason,
      elapsedMs: 0,
      totalMs: MOCK_ALARM_STATE.runtime.ringing ? 1200 : 0,
    };
  }
  return parseJson<BuzzerStatusResponse>(await fetch('/api/buzzer/status', { cache: 'no-store' }));
}

export async function testBuzzer(
  pattern: BuzzerPattern,
  isMock: boolean,
): Promise<BuzzerStatusResponse> {
  if (isMock) {
    if (mockStopTimer !== null) window.clearTimeout(mockStopTimer);
    MOCK_ALARM_STATE.runtime.ringing = true;
    MOCK_ALARM_STATE.runtime.reason = 'manual';
    MOCK_ALARM_STATE.runtime.pattern = pattern;
    const ms = pattern === 'alarm_double' ? 4000 : 1500;
    mockStopTimer = window.setTimeout(() => {
      MOCK_ALARM_STATE.runtime.ringing = false;
      MOCK_ALARM_STATE.runtime.reason = 'none';
      mockStopTimer = null;
    }, ms);
    return loadBuzzerStatus(true);
  }
  return parseJson<BuzzerStatusResponse>(
    await fetch('/api/buzzer/test', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ pattern }),
    }),
  );
}

export async function stopBuzzer(isMock: boolean): Promise<BuzzerStatusResponse> {
  if (isMock) {
    if (mockStopTimer !== null) {
      window.clearTimeout(mockStopTimer);
      mockStopTimer = null;
    }
    MOCK_ALARM_STATE.runtime.ringing = false;
    MOCK_ALARM_STATE.runtime.reason = 'none';
    return loadBuzzerStatus(true);
  }
  return parseJson<BuzzerStatusResponse>(await fetch('/api/buzzer/stop', { method: 'POST' }));
}

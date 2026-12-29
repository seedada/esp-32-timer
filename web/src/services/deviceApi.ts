/**
 * 功能：封装设备系统诊断与外观配置/临时预览 API。请求前决定是否模拟，避免代理失败被误报为成功。
 * 参数：开发时未配置 VITE_DEVICE_HOST 默认模拟；?mock=1 / ?preview=1 可强制模拟。
 * 用法：const { data, isMock } = await loadSystemInfo();
 */
import { deviceRequest } from './deviceRequest.ts';
import type { SystemInfo } from '../types/device';
import type { ThemeKind, UiConfig, UiConfigResponse } from '../types/ui';
import { resolveAppliedBrightness, resolveEffectiveTheme } from '../utils/appearance';
import { DEFAULT_UI_CONFIG, MOCK_SYSTEM_INFO } from './mockData';

let mockConfig: UiConfig = { ...DEFAULT_UI_CONFIG };
let mockPreviewActive = false;
let mockPreviewTheme: ThemeKind = 'dark';
let mockPreviewBrightness: number | null = null;
let mockPreviewUntil = 0;

export function isPreviewQueryEnabled(): boolean {
  if (__MOCK_DEVICE__) return true;
  if (typeof window === 'undefined') {
    return false;
  }
  const params = new URLSearchParams(window.location.search);
  return params.get('preview') === '1' || params.get('mock') === '1';
}

export function shouldUseScenarioToolbar(): boolean {
  return import.meta.env.DEV || isPreviewQueryEnabled();
}

function buildMockUiResponse(): UiConfigResponse {
  const now = new Date();
  const minutes = now.getHours() * 60 + now.getMinutes();
  const remaining = mockPreviewActive
    ? Math.max(0, Math.ceil((mockPreviewUntil - Date.now()) / 1000))
    : 0;
  if (remaining === 0) {
    mockPreviewActive = false;
  }
  const resolvedTheme = resolveEffectiveTheme(
    mockConfig,
    false,
    minutes,
    mockPreviewActive,
    mockPreviewTheme,
  );
  const appliedBrightness = resolveAppliedBrightness(
    mockConfig,
    resolvedTheme,
    mockPreviewActive,
    mockPreviewBrightness,
  );
  return {
    config: { ...mockConfig },
    runtime: {
      resolvedTheme,
      timeSynced: false,
      currentMinutes: minutes,
      appliedBrightness,
      previewActive: mockPreviewActive,
      previewRemainingSeconds: remaining,
    },
  };
}

export interface ApiResult<T> {
  data: T;
  isMock: boolean;
}

export async function loadSystemInfo(): Promise<ApiResult<SystemInfo>> {
  if (isPreviewQueryEnabled()) {
    return { data: structuredClone(MOCK_SYSTEM_INFO), isMock: true };
  }
  try {
    const response = await deviceRequest('/api/system/info', {
      cache: 'no-store',
      headers: { Accept: 'application/json' },
    });
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    return { data: (await response.json()) as SystemInfo, isMock: false };
  } catch {
    throw new Error('无法读取设备状态接口 /api/system/info');
  }
}

export async function loadUiConfig(): Promise<ApiResult<UiConfigResponse>> {
  if (isPreviewQueryEnabled()) {
    return { data: buildMockUiResponse(), isMock: true };
  }
  try {
    const response = await deviceRequest('/api/ui/config', {
      headers: { Accept: 'application/json' },
    });
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    return { data: (await response.json()) as UiConfigResponse, isMock: false };
  } catch {
    throw new Error('无法读取外观配置接口 /api/ui/config');
  }
}

export async function saveUiConfig(next: UiConfig, forceMock: boolean): Promise<ApiResult<UiConfigResponse>> {
  if (forceMock || isPreviewQueryEnabled()) {
    mockConfig = { ...next };
    mockPreviewActive = false;
    mockPreviewBrightness = null;
    return { data: buildMockUiResponse(), isMock: true };
  }
  const response = await deviceRequest('/api/ui/config', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Accept: 'application/json' },
    body: JSON.stringify(next),
  });
  if (!response.ok) {
    throw new Error(`保存失败（HTTP ${response.status}）`);
  }
  return { data: (await response.json()) as UiConfigResponse, isMock: false };
}

export async function sendUiPreview(
  payload: { theme: ThemeKind | null; brightness?: number | null; durationSeconds?: number },
  forceMock: boolean,
): Promise<ApiResult<UiConfigResponse>> {
  if (forceMock || isPreviewQueryEnabled()) {
    if (payload.theme === null) {
      mockPreviewActive = false;
      mockPreviewBrightness = null;
    } else {
      mockPreviewActive = true;
      mockPreviewTheme = payload.theme;
      mockPreviewBrightness = payload.brightness ?? null;
      mockPreviewUntil = Date.now() + (payload.durationSeconds ?? 30) * 1000;
    }
    return { data: buildMockUiResponse(), isMock: true };
  }
  const response = await deviceRequest('/api/ui/preview', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Accept: 'application/json' },
    body: JSON.stringify(payload),
  });
  if (!response.ok) {
    throw new Error(`预览请求失败（HTTP ${response.status}）`);
  }
  return { data: (await response.json()) as UiConfigResponse, isMock: false };
}

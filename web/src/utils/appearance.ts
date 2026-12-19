/**
 * 功能：与固件 src/ui/ui_schedule.cpp 完全一致的定时浅/深色切换与亮度解析纯函数。
 * 原因：确保用户在网页上拖动模拟时间或编辑切换时刻时，预览结果与真机行为一致。
 */
import { UI_DEFAULTS, type ThemeKind } from '../generated/uiTokens';
import type { UiConfig } from '../types/ui';

export function clampMinutes(value: number): number {
  const n = Math.round(Number.isFinite(value) ? value : 0);
  return Math.min(1439, Math.max(0, n));
}

export function clampBrightness(value: number): number {
  const n = Math.round(Number.isFinite(value) ? value : UI_DEFAULTS.dayBrightness);
  return Math.min(UI_DEFAULTS.maxBrightness, Math.max(UI_DEFAULTS.minBrightness, n));
}

export function minutesToTimeString(minutes: number): string {
  const m = clampMinutes(minutes);
  const hh = Math.floor(m / 60);
  const mm = m % 60;
  return `${String(hh).padStart(2, '0')}:${String(mm).padStart(2, '0')}`;
}

export function timeStringToMinutes(text: string): number {
  const match = /^(\d{1,2}):(\d{1,2})$/.exec(text.trim());
  if (!match) {
    return 0;
  }
  const hh = Math.min(23, Math.max(0, Number(match[1])));
  const mm = Math.min(59, Math.max(0, Number(match[2])));
  return hh * 60 + mm;
}

export function resolveEffectiveTheme(
  cfg: UiConfig,
  timeSynced: boolean,
  nowMinutes: number,
  previewActive = false,
  previewTheme: ThemeKind = 'dark',
): ThemeKind {
  if (previewActive) {
    return previewTheme;
  }
  if (cfg.appearanceMode === 'light') {
    return 'light';
  }
  if (cfg.appearanceMode === 'dark') {
    return 'dark';
  }
  if (!timeSynced || cfg.lightStartMinutes === cfg.darkStartMinutes) {
    return cfg.fallbackTheme;
  }
  const now = clampMinutes(nowMinutes);
  if (cfg.lightStartMinutes < cfg.darkStartMinutes) {
    return now >= cfg.lightStartMinutes && now < cfg.darkStartMinutes ? 'light' : 'dark';
  }
  return now >= cfg.lightStartMinutes || now < cfg.darkStartMinutes ? 'light' : 'dark';
}

export function resolveAppliedBrightness(
  cfg: UiConfig,
  effectiveTheme: ThemeKind,
  previewActive = false,
  previewBrightness: number | null = null,
): number {
  if (previewActive && previewBrightness !== null) {
    return clampBrightness(previewBrightness);
  }
  if (!cfg.autoBrightness) {
    return clampBrightness(cfg.dayBrightness);
  }
  return effectiveTheme === 'light'
    ? clampBrightness(cfg.dayBrightness)
    : clampBrightness(cfg.nightBrightness);
}

export function brightnessToPercent(duty: number): number {
  return Math.round((clampBrightness(duty) / UI_DEFAULTS.maxBrightness) * 100);
}

export function getDayPeriodLabel(hour: number): string {
  const h = ((Math.floor(hour) % 24) + 24) % 24;
  if (h < 5) return '凌晨';
  if (h < 11) return '上午';
  if (h < 13) return '中午';
  if (h < 18) return '下午';
  return '晚上';
}

export function formatUptimeClock(totalSeconds: number): string {
  const s = Math.max(0, Math.floor(totalSeconds));
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  const sec = s % 60;
  return `${String(h).padStart(2, '0')}:${String(m).padStart(2, '0')}:${String(sec).padStart(2, '0')}`;
}

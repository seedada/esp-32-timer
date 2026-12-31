/**
 * 功能：与固件 include/ui/ui_schedule.h 一致的浅/深色切换、每日定时息屏与亮度解析纯函数。
 * 原因：确保网页草稿预览、设备时间推进与真机背光控制使用同一套区间语义。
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

/**
 * 功能：严格解析 HH:MM 为当日分钟数；空值或非法格式返回 null，避免清空输入被误转为 00:00。
 * 参数：text 时间输入值，例如 "23:00"。
 */
export function parseTimeStringToMinutes(text: string): number | null {
  const match = /^(\d{1,2}):(\d{2})$/.exec(text.trim());
  if (!match) {
    return null;
  }
  const hh = Number(match[1]);
  const mm = Number(match[2]);
  if (!Number.isInteger(hh) || !Number.isInteger(mm) || hh < 0 || hh > 23 || mm < 0 || mm > 59) {
    return null;
  }
  return hh * 60 + mm;
}

export function timeStringToMinutes(text: string): number {
  return parseTimeStringToMinutes(text) ?? 0;
}

/**
 * 功能：判断时刻 nowMinutes 是否命中每日左闭右开区间 [startMinutes, endMinutes)。
 * 参数：startMinutes/endMinutes 为 0..1439；相等返回 false，start > end 表示跨午夜。
 */
export function isInDailyWindow(startMinutes: number, endMinutes: number, nowMinutes: number): boolean {
  if (
    !Number.isInteger(startMinutes) ||
    !Number.isInteger(endMinutes) ||
    startMinutes < 0 ||
    startMinutes > 1439 ||
    endMinutes < 0 ||
    endMinutes > 1439 ||
    startMinutes === endMinutes
  ) {
    return false;
  }
  const now = clampMinutes(nowMinutes);
  if (startMinutes < endMinutes) {
    return now >= startMinutes && now < endMinutes;
  }
  return now >= startMinutes || now < endMinutes;
}

export function isScreenOffCrossDay(startMinutes: number, endMinutes: number): boolean {
  return startMinutes > endMinutes;
}

/**
 * 功能：校验定时息屏参数合法性，与固件 POST /api/ui/config 保持一致。
 * 返回：错误说明文案，合法时返回 null。
 */
export function validateScreenOffSchedule(
  cfg: Pick<UiConfig, 'screenOffEnabled' | 'screenOffStartMinutes' | 'screenOffEndMinutes'>,
): string | null {
  if (typeof cfg.screenOffEnabled !== 'boolean') {
    return '定时息屏开关格式无效';
  }
  const validMin = (v: number) => Number.isInteger(v) && v >= 0 && v <= 1439;
  if (!validMin(cfg.screenOffStartMinutes) || !validMin(cfg.screenOffEndMinutes)) {
    return '息屏或亮屏时间须为有效的 24 小时时刻';
  }
  if (cfg.screenOffEnabled && cfg.screenOffStartMinutes === cfg.screenOffEndMinutes) {
    return '息屏时间与亮屏时间不能相同';
  }
  return null;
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
  return isInDailyWindow(cfg.lightStartMinutes, cfg.darkStartMinutes, nowMinutes) ? 'light' : 'dark';
}

/**
 * 功能：判断当前是否应执行定时息屏；仅在开关开启、已校时、无真机试看且命中时段时为 true。
 */
export function isScreenOffActive(
  cfg: UiConfig,
  timeSynced: boolean,
  nowMinutes: number,
  previewActive = false,
): boolean {
  if (!cfg.screenOffEnabled || !timeSynced || previewActive) {
    return false;
  }
  return isInDailyWindow(cfg.screenOffStartMinutes, cfg.screenOffEndMinutes, nowMinutes);
}

export function resolveAppliedBrightness(
  cfg: UiConfig,
  effectiveTheme: ThemeKind,
  previewActive = false,
  previewBrightness: number | null = null,
  screenOff = false,
): number {
  if (previewActive && previewBrightness !== null) {
    return clampBrightness(previewBrightness);
  }
  if (screenOff && !previewActive) {
    return 0;
  }
  if (!cfg.autoBrightness) {
    return clampBrightness(cfg.dayBrightness);
  }
  return effectiveTheme === 'light'
    ? clampBrightness(cfg.dayBrightness)
    : clampBrightness(cfg.nightBrightness);
}

export function brightnessToPercent(duty: number): number {
  if (Number.isFinite(duty) && duty <= 0) {
    return 0;
  }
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

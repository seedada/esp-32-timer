/**
 * 功能：定义外观设置、实时运行态、动态天气图标与电脑端模拟场景契约。
 * 用法：import type { UiConfig, ClockPreviewData } from '../types/ui';
 */
import type { AppearanceMode, ThemeKind } from '../generated/uiTokens';

export type { AppearanceMode, ThemeKind };

export type WeatherIconId =
  | 'pending'
  | 'sunny'
  | 'clear_night'
  | 'partly_cloudy'
  | 'cloudy'
  | 'overcast'
  | 'rain_light'
  | 'rain_heavy'
  | 'thunderstorm'
  | 'snow'
  | 'fog'
  | 'windy';

export type AdminTabId = 'overview' | 'appearance' | 'network' | 'weather' | 'history' | 'alarm' | 'device';

export interface UiConfig {
  appearanceMode: AppearanceMode;
  lightStartMinutes: number;
  darkStartMinutes: number;
  fallbackTheme: ThemeKind;
  autoBrightness: boolean;
  dayBrightness: number;
  nightBrightness: number;
  showSeconds: boolean;
  use24Hour: boolean;
  screenOffEnabled: boolean;
  screenOffStartMinutes: number;
  screenOffEndMinutes: number;
}

export interface UiRuntimeState {
  resolvedTheme: ThemeKind;
  timeSynced: boolean;
  currentMinutes: number;
  appliedBrightness: number;
  previewActive: boolean;
  previewRemainingSeconds: number;
  screenOff: boolean;
}

export interface UiConfigResponse {
  config: UiConfig;
  runtime: UiRuntimeState;
}

export interface ForecastItem {
  dayLabel: string;
  icon: WeatherIconId;
  lowC: number;
  highC: number;
  valid: boolean;
}

export interface ClockPreviewData {
  theme: ThemeKind;
  timeSynced: boolean;
  hour: number;
  minute: number;
  second: number;
  month: number;
  day: number;
  weekday: number;
  uptimeSeconds: number;
  showSeconds: boolean;
  use24Hour: boolean;
  locationText: string;
  ipText: string;
  wifiConnected: boolean;
  apMode: boolean;
  tfMounted: boolean;
  showQrOverlay?: boolean;
  apSsid?: string;
  apIp?: string;
  weatherValid: boolean;
  weatherProviderLabel?: string;
  weatherError?: string;
  weatherLoading?: boolean;
  weatherIcon: WeatherIconId;
  outdoorTempC: number | null;
  weatherText: string;
  weatherSubText: string;
  sensorValid: boolean;
  sensorModel: string;
  indoorHumidityPct: number | null;
  indoorTempC: number | null;
  indoorPressureKpa: number | null;
  forecast: ForecastItem[];
}

export type WifiSimState = 'connected' | 'ap' | 'offline';

export interface PreviewScenario {
  enabled: boolean;
  timeSynced: boolean;
  minutes: number;
  second: number;
  weatherPreset: WeatherIconId;
  sensorOnline: boolean;
  tfMounted: boolean;
  wifiState: WifiSimState;
  showQrOverlay: boolean;
}

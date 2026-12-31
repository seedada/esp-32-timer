/**
 * 功能：提供与真实 ESP32-D0WD / BMP280 / 16GB TF 卡硬件一致的本地模拟数据与天气场景预设。
 * 原因：严禁在模拟数据中填充不存在的室内湿度（BMP280 仅含温度与气压）。
 */
import { UI_DEFAULTS } from '../generated/uiTokens';
import type { SystemInfo } from '../types/device';
import type { ForecastItem, UiConfig, WeatherIconId } from '../types/ui';

/** 仅供预览：联网用文档保留地址，配网热点沿用六位后缀格式，例如用 apSsid 生成二维码。 */
export const DEMO_NETWORK = {
  ip: '192.0.2.100',
  apSsid: 'WeatherClock-000000',
  ssid: 'Demo-WiFi',
  guest: 'Demo-Guest',
} as const;

export const MOCK_SYSTEM_INFO: SystemInfo = {
  firmwareVersion: __FIRMWARE_VERSION__,
  buildTime: '本地模拟预览',
  chipModel: 'ESP32-D0WD',
  uptimeSeconds: 1842,
  freeHeapBytes: 190464,
  heapBytes: 327680,
  cpuLoadPct: 14,
  cpuMHz: 240,
  wifiConnected: true,
  wifiRssi: -52,
  ipAddress: DEMO_NETWORK.ip,
  storage: {
    plan: 'Plan B 16MB (2x4MB App + 7.94MB LittleFS)',
    flashBytes: 16 * 1024 * 1024,
    littlefsReady: false,
    littlefsTotalBytes: 8323072,
    littlefsUsedBytes: 0,
  },
  display: {
    ready: true,
    driver: 'ILI9486 8-bit Parallel (Factory Init)',
    width: 480,
    height: 320,
    rotation: 3,
    backlightDuty: 1000,
    backlightMaxDuty: 1023,
  },
  tfCard: {
    cardReady: true,
    mounted: true,
    stage: 'mounted_ro',
    error: 'OK (只读保护)',
    sectorCount: 31948800,
    rawR7Hex: '0x000001AA',
    expectedCrcHex: '0xAB13',
    receivedCrcHex: '0x0000',
    hasCsd: true,
    csdHex: '400E00325B59000079DF7F800A404000',
    csdCrc7Ok: false,
    capacityMb: 15600,
    readOnly: true,
    cmd59R1Hex: '0x00',
    sector0SigHex: '0x55AA',
    sector0ExpectedCrcHex: '0x7A86',
    sector0ReceivedCrcHex: '0x7A86',
    rootFileCount: 11,
    rootFilesSample: 'System Volume Information, 2025v.csv',
  },
  sensor: {
    detected: true,
    model: 'BMP280+DHT22',
    dhtPin: 32,
    dhtType: 22,
    dhtStatus: 'ok',
    i2cAddressHex: '0x76',
    scannedAddresses: ['0x76'],
    temperatureC: 23.4,
    humidityPct: 56,
    pressureKpa: 101.28,
  },
};

export const DEFAULT_UI_CONFIG: UiConfig = {
  appearanceMode: UI_DEFAULTS.appearanceMode,
  lightStartMinutes: UI_DEFAULTS.lightStartMinutes,
  darkStartMinutes: UI_DEFAULTS.darkStartMinutes,
  fallbackTheme: UI_DEFAULTS.fallbackTheme,
  autoBrightness: UI_DEFAULTS.autoBrightness,
  dayBrightness: UI_DEFAULTS.dayBrightness,
  nightBrightness: UI_DEFAULTS.nightBrightness,
  showSeconds: UI_DEFAULTS.showSeconds,
  use24Hour: UI_DEFAULTS.use24Hour,
  screenOffEnabled: false,
  screenOffStartMinutes: 1380,
  screenOffEndMinutes: 420,
};

export interface WeatherPreset {
  id: WeatherIconId;
  label: string;
  valid: boolean;
  tempC: number | null;
  text: string;
  subText: string;
  forecast: ForecastItem[];
}

const DAYS = ['今天', '明天', '后天'] as const;
const PRESET_ROWS: Array<[WeatherIconId, string, number | null, string, string, Array<[WeatherIconId, number, number]>]> = [
  ['pending', '待接入', null, '待接入天气源', '暂无数据', []],
  ['sunny', '晴', 21, '晴朗', '42% · 东南2级', [['sunny', 12, 21], ['partly_cloudy', 11, 19], ['rain_light', 9, 16]]],
  ['clear_night', '晴夜', 13, '晴夜', '55% · 微风', [['clear_night', 10, 18], ['sunny', 11, 22], ['cloudy', 12, 20]]],
  ['partly_cloudy', '晴转多云', 18, '晴转多云', '50% · 东风2级', [['partly_cloudy', 11, 18], ['cloudy', 10, 17], ['sunny', 12, 21]]],
  ['cloudy', '多云', 16, '多云', '61% · 北风2级', [['cloudy', 11, 16], ['overcast', 9, 14], ['sunny', 10, 18]]],
  ['rain_light', '小雨', 14, '小雨', '82% · 东北3级', [['rain_light', 10, 14], ['cloudy', 9, 16], ['partly_cloudy', 11, 19]]],
  ['rain_heavy', '大雨', 12, '大雨', '94% · 偏北4级', [['rain_heavy', 9, 12], ['rain_light', 8, 13], ['cloudy', 9, 17]]],
  ['thunderstorm', '雷阵雨', 23, '雷阵雨', '88% · 南风4级', [['thunderstorm', 18, 24], ['rain_light', 17, 22], ['sunny', 19, 27]]],
  ['snow', '小雪', -2, '小雪', '76% · 西北3级', [['snow', -6, -1], ['cloudy', -8, 0], ['sunny', -5, 2]]],
  ['fog', '雾霾', 9, '轻雾', '85% · 静风', [['fog', 6, 11], ['windy', 5, 13], ['sunny', 7, 16]]],
  ['windy', '大风', 15, '大风', '38% · 西北5级', [['windy', 8, 15], ['sunny', 9, 18], ['partly_cloudy', 11, 20]]],
];

export const WEATHER_PRESETS: WeatherPreset[] = PRESET_ROWS.map(([id, label, tempC, text, subText, fc]) => ({
  id,
  label,
  valid: tempC !== null,
  tempC,
  text,
  subText,
  forecast: fc.map(([icon, lowC, highC], i) => ({ dayLabel: DAYS[i], icon, lowC, highC, valid: true })),
}));

export function getWeatherPreset(id: WeatherIconId): WeatherPreset {
  return WEATHER_PRESETS.find((p) => p.id === id) ?? WEATHER_PRESETS[0];
}

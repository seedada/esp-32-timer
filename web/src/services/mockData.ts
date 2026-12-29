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

export const WEATHER_PRESETS: WeatherPreset[] = [
  {
    id: 'pending',
    label: '待接入',
    valid: false,
    tempC: null,
    text: '待接入天气源',
    subText: '暂无数据',
    forecast: [],
  },
  {
    id: 'sunny',
    label: '晴',
    valid: true,
    tempC: 21,
    text: '晴朗',
    subText: '42% · 东南2级',
    forecast: [
      { dayLabel: '今天', icon: 'sunny', lowC: 12, highC: 21, valid: true },
      { dayLabel: '明天', icon: 'partly_cloudy', lowC: 11, highC: 19, valid: true },
      { dayLabel: '后天', icon: 'rain_light', lowC: 9, highC: 16, valid: true },
    ],
  },
  {
    id: 'clear_night',
    label: '晴夜',
    valid: true,
    tempC: 13,
    text: '晴夜',
    subText: '55% · 微风',
    forecast: [
      { dayLabel: '今天', icon: 'clear_night', lowC: 10, highC: 18, valid: true },
      { dayLabel: '明天', icon: 'sunny', lowC: 11, highC: 22, valid: true },
      { dayLabel: '后天', icon: 'cloudy', lowC: 12, highC: 20, valid: true },
    ],
  },
  {
    id: 'partly_cloudy',
    label: '晴转多云',
    valid: true,
    tempC: 18,
    text: '晴转多云',
    subText: '50% · 东风2级',
    forecast: [
      { dayLabel: '今天', icon: 'partly_cloudy', lowC: 11, highC: 18, valid: true },
      { dayLabel: '明天', icon: 'cloudy', lowC: 10, highC: 17, valid: true },
      { dayLabel: '后天', icon: 'sunny', lowC: 12, highC: 21, valid: true },
    ],
  },
  {
    id: 'cloudy',
    label: '多云',
    valid: true,
    tempC: 16,
    text: '多云',
    subText: '61% · 北风2级',
    forecast: [
      { dayLabel: '今天', icon: 'cloudy', lowC: 11, highC: 16, valid: true },
      { dayLabel: '明天', icon: 'overcast', lowC: 9, highC: 14, valid: true },
      { dayLabel: '后天', icon: 'sunny', lowC: 10, highC: 18, valid: true },
    ],
  },
  {
    id: 'rain_light',
    label: '小雨',
    valid: true,
    tempC: 14,
    text: '小雨',
    subText: '82% · 东北3级',
    forecast: [
      { dayLabel: '今天', icon: 'rain_light', lowC: 10, highC: 14, valid: true },
      { dayLabel: '明天', icon: 'cloudy', lowC: 9, highC: 16, valid: true },
      { dayLabel: '后天', icon: 'partly_cloudy', lowC: 11, highC: 19, valid: true },
    ],
  },
  {
    id: 'rain_heavy',
    label: '大雨',
    valid: true,
    tempC: 12,
    text: '大雨',
    subText: '94% · 偏北4级',
    forecast: [
      { dayLabel: '今天', icon: 'rain_heavy', lowC: 9, highC: 12, valid: true },
      { dayLabel: '明天', icon: 'rain_light', lowC: 8, highC: 13, valid: true },
      { dayLabel: '后天', icon: 'cloudy', lowC: 9, highC: 17, valid: true },
    ],
  },
  {
    id: 'thunderstorm',
    label: '雷阵雨',
    valid: true,
    tempC: 23,
    text: '雷阵雨',
    subText: '88% · 南风4级',
    forecast: [
      { dayLabel: '今天', icon: 'thunderstorm', lowC: 18, highC: 24, valid: true },
      { dayLabel: '明天', icon: 'rain_light', lowC: 17, highC: 22, valid: true },
      { dayLabel: '后天', icon: 'sunny', lowC: 19, highC: 27, valid: true },
    ],
  },
  {
    id: 'snow',
    label: '小雪',
    valid: true,
    tempC: -2,
    text: '小雪',
    subText: '76% · 西北3级',
    forecast: [
      { dayLabel: '今天', icon: 'snow', lowC: -6, highC: -1, valid: true },
      { dayLabel: '明天', icon: 'cloudy', lowC: -8, highC: 0, valid: true },
      { dayLabel: '后天', icon: 'sunny', lowC: -5, highC: 2, valid: true },
    ],
  },
  {
    id: 'fog',
    label: '雾霾',
    valid: true,
    tempC: 9,
    text: '轻雾',
    subText: '85% · 静风',
    forecast: [
      { dayLabel: '今天', icon: 'fog', lowC: 6, highC: 11, valid: true },
      { dayLabel: '明天', icon: 'windy', lowC: 5, highC: 13, valid: true },
      { dayLabel: '后天', icon: 'sunny', lowC: 7, highC: 16, valid: true },
    ],
  },
  {
    id: 'windy',
    label: '大风',
    valid: true,
    tempC: 15,
    text: '大风',
    subText: '38% · 西北5级',
    forecast: [
      { dayLabel: '今天', icon: 'windy', lowC: 8, highC: 15, valid: true },
      { dayLabel: '明天', icon: 'sunny', lowC: 9, highC: 18, valid: true },
      { dayLabel: '后天', icon: 'partly_cloudy', lowC: 11, highC: 20, valid: true },
    ],
  },
];

export function getWeatherPreset(id: WeatherIconId): WeatherPreset {
  return WEATHER_PRESETS.find((p) => p.id === id) ?? WEATHER_PRESETS[0];
}

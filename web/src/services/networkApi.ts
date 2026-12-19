/**
 * 功能：封装 /api/network/* 与 /api/weather/* 接口，本地开发或 ?preview=1 自动回退模拟数据。
 */
import type {
  NetworkStatus,
  WeatherConfigResponse,
  WeatherProvider,
  WifiRequest,
  WifiScanResponse,
} from '../types/network';
import { WIFI_LIMIT } from '../types/network';
import { isPreviewQueryEnabled } from './deviceApi';

let mockNet: NetworkStatus = {
  configured: true,
  connected: true,
  apActive: false,
  showingQr: false,
  ntpConfigured: true,
  timeSynced: true,
  rssi: -54,
  ssid: 'Home-WiFi (模拟)',
  hasPassword: true,
  savedNetworks: [
    { ssid: 'Home-WiFi (模拟)', hasPassword: true },
    { ssid: 'Studio-Guest', hasPassword: false },
  ],
  ip: '192.168.1.108',
  apSsid: 'WeatherClock-A1B2C3',
  apIp: '192.168.4.1',
  qrPayload: 'WIFI:T:nopass;S:WeatherClock-A1B2C3;;',
  localTime: '2026-12-19 13:45:00',
};

let mockWeather: WeatherConfigResponse = {
  config: {
    provider: 'openmeteo',
    cityName: '北京',
    latitude: 39.9042,
    longitude: 116.4074,
    hasAmapKey: false,
    amapKeyMask: '',
    mojiUrl: '',
    hasCustomCa: false,
    builtinRootCaCount: 5,
  },
  state: {
    valid: true,
    loading: false,
    provider: 'openmeteo',
    cityName: '北京',
    icon: 'partly_cloudy',
    tempC: 12,
    hasHumidity: true,
    humidityPct: 45,
    hasPressure: true,
    pressureKpa: 101.8,
    description: '多云',
    windText: '2级风',
    updatedEpoch: Math.floor(Date.now() / 1000) - 120,
    lastError: '',
    tlsErrorCode: 0,
    usedCustomCa: false,
    forecast: [
      { valid: true, dayLabel: '今天', icon: 'partly_cloudy', lowC: 3, highC: 12 },
      { valid: true, dayLabel: '明天', icon: 'sunny', lowC: 1, highC: 11 },
      { valid: true, dayLabel: '后天', icon: 'cloudy', lowC: 2, highC: 10 },
    ],
  },
};

export async function loadNetworkStatus(): Promise<NetworkStatus> {
  if (isPreviewQueryEnabled()) return { ...mockNet };
  try {
    const res = await fetch('/api/network/status', { headers: { Accept: 'application/json' } });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    return (await res.json()) as NetworkStatus;
  } catch {
    throw new Error('无法读取网络状态 /api/network/status');
  }
}

export async function scanWifiNetworks(forceMock: boolean): Promise<WifiScanResponse> {
  if (forceMock || isPreviewQueryEnabled()) {
    return {
      scanning: false,
      networks: [
        { ssid: 'Home-WiFi-2.4G', rssi: -48, secured: true },
        { ssid: 'Studio-Guest', rssi: -63, secured: false },
        { ssid: 'LivingRoom_MESH', rssi: -71, secured: true },
      ],
    };
  }
  const res = await fetch('/api/network/scan', { headers: { Accept: 'application/json' } });
  if (!res.ok && res.status !== 202) throw new Error(`扫描失败（HTTP ${res.status}）`);
  return (await res.json()) as WifiScanResponse;
}

/**
 * payload 按 SSID 引用凭据，forceMock 为真时仅模拟密码是否存在，不存储密码原文。
 * 例如 updateWifi({ action: 'forget', ssid: 'Studio-Guest' }, true)。
 */
export async function updateWifi(payload: WifiRequest, forceMock: boolean): Promise<NetworkStatus> {
  const full = `最多保存 ${WIFI_LIMIT} 个 Wi-Fi，请先删除一个网络`;
  if (forceMock || isPreviewQueryEnabled()) {
    const savedNetworks = [...(mockNet.savedNetworks ?? [])];
    const { ssid } = payload;
    const index = savedNetworks.findIndex((item) => item.ssid === ssid);
    let selected = ssid;
    if ('action' in payload) {
      if (index < 0) throw new Error('该 Wi-Fi 未保存');
      if (payload.action === 'forget') {
        savedNetworks.splice(index, 1);
        selected = mockNet.ssid === ssid ? savedNetworks[0]?.ssid ?? '' : mockNet.ssid;
      }
    } else {
      if (index < 0 && savedNetworks.length >= WIFI_LIMIT) throw new Error(full);
      const hasPassword = payload.keepExistingPassword
        ? Boolean(savedNetworks[index]?.hasPassword)
        : Boolean(payload.password);
      savedNetworks[index < 0 ? savedNetworks.length : index] = { ssid, hasPassword };
    }
    mockNet = {
      ...mockNet,
      savedNetworks,
      configured: Boolean(selected),
      connected: Boolean(selected),
      apActive: !selected,
      ip: selected ? '192.168.1.108' : '',
      rssi: selected ? -54 : 0,
      ssid: selected,
      hasPassword: Boolean(savedNetworks.find((item) => item.ssid === selected)?.hasPassword),
      showingQr: !selected,
    };
    return { ...mockNet };
  }
  const res = await fetch('/api/network/wifi', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Accept: 'application/json' },
    body: JSON.stringify(payload),
  });
  if (!res.ok) {
    const body = await res.json().catch(() => null);
    if (body?.error === 'wifi_limit') throw new Error(full);
    throw new Error(`Wi-Fi 操作失败（HTTP ${res.status}）`);
  }
  return (await res.json()) as NetworkStatus;
}

export async function togglePortalQr(
  showQr: boolean,
  forceMock: boolean,
  durationSeconds = 60,
): Promise<NetworkStatus> {
  if (forceMock || isPreviewQueryEnabled()) {
    mockNet = { ...mockNet, showingQr: showQr, apActive: showQr ? true : mockNet.apActive };
    return { ...mockNet };
  }
  const res = await fetch('/api/network/portal', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Accept: 'application/json' },
    body: JSON.stringify({ showQr, durationSeconds }),
  });
  if (!res.ok) throw new Error(`切换二维码失败（HTTP ${res.status}）`);
  return (await res.json()) as NetworkStatus;
}

export async function loadWeatherConfig(): Promise<WeatherConfigResponse> {
  if (isPreviewQueryEnabled()) return structuredClone(mockWeather);
  try {
    const res = await fetch('/api/weather/config', { headers: { Accept: 'application/json' } });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    return (await res.json()) as WeatherConfigResponse;
  } catch {
    throw new Error('无法读取天气配置 /api/weather/config');
  }
}

export async function saveWeatherConfig(
  payload: {
    provider: WeatherProvider;
    cityName: string;
    latitude: number;
    longitude: number;
    amapKey?: string;
    clearAmapKey?: boolean;
    mojiUrl?: string;
  },
  forceMock: boolean,
): Promise<WeatherConfigResponse> {
  if (forceMock || isPreviewQueryEnabled()) {
    mockWeather.config = {
      ...mockWeather.config,
      provider: payload.provider,
      cityName: payload.cityName,
      latitude: payload.latitude,
      longitude: payload.longitude,
      hasAmapKey: payload.clearAmapKey
        ? false
        : Boolean(payload.amapKey) || mockWeather.config.hasAmapKey,
      amapKeyMask: payload.clearAmapKey
        ? ''
        : payload.amapKey
          ? `****${payload.amapKey.slice(-4)}`
          : mockWeather.config.amapKeyMask,
      mojiUrl: payload.mojiUrl ?? mockWeather.config.mojiUrl,
    };
    mockWeather.state.provider = payload.provider;
    mockWeather.state.cityName = payload.cityName;
    return structuredClone(mockWeather);
  }
  const res = await fetch('/api/weather/config', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Accept: 'application/json' },
    body: JSON.stringify(payload),
  });
  if (!res.ok) throw new Error(`保存天气配置失败（HTTP ${res.status}）`);
  return (await res.json()) as WeatherConfigResponse;
}

export async function triggerWeatherRefresh(forceMock: boolean): Promise<WeatherConfigResponse> {
  if (forceMock || isPreviewQueryEnabled()) {
    mockWeather.state.updatedEpoch = Math.floor(Date.now() / 1000);
    return structuredClone(mockWeather);
  }
  const res = await fetch('/api/weather/refresh', {
    method: 'POST',
    headers: { Accept: 'application/json' },
  });
  if (!res.ok) throw new Error(`触发刷新失败（HTTP ${res.status}）`);
  return (await res.json()) as WeatherConfigResponse;
}

export async function saveCustomCaPem(
  pem: string | null,
  forceMock: boolean,
): Promise<WeatherConfigResponse> {
  if (forceMock || isPreviewQueryEnabled()) {
    mockWeather.config.hasCustomCa = Boolean(pem && pem.trim().length > 0);
    return structuredClone(mockWeather);
  }
  const res = await fetch('/api/weather/ca', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Accept: 'application/json' },
    body: JSON.stringify({ pem }),
  });
  if (!res.ok) {
    const body = (await res.json().catch(() => ({}))) as { error?: string };
    throw new Error(body.error || `证书保存失败（HTTP ${res.status}）`);
  }
  return (await res.json()) as WeatherConfigResponse;
}

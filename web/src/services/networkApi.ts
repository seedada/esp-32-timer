/**
 * 功能：封装 /api/network/* 与 /api/weather/* 接口，本地开发或 ?preview=1 自动回退模拟数据。
 */
import type {
  NetworkStatus,
  WeatherConfigResponse,
  WeatherUpdate,
  WifiRequest,
  WifiScanResponse,
} from '../types/network';
import { deviceRequest } from './deviceRequest.ts';
import { WIFI_LIMIT } from '../types/network';
import { DEMO_NETWORK } from './mockData';
import { isPreviewQueryEnabled } from './deviceApi';

let mockNet: NetworkStatus = {
  configured: true,
  connected: true,
  apActive: false,
  showingQr: false,
  ntpConfigured: true,
  timeSynced: true,
  rssi: -54,
  ssid: DEMO_NETWORK.ssid,
  hasPassword: true,
  savedNetworks: [
    { ssid: DEMO_NETWORK.ssid, hasPassword: true },
    { ssid: DEMO_NETWORK.guest, hasPassword: false },
  ],
  ip: DEMO_NETWORK.ip,
  apSsid: DEMO_NETWORK.apSsid,
  apIp: '192.168.4.1',
  qrPayload: `WIFI:T:nopass;S:${DEMO_NETWORK.apSsid};;`,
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
    tencentProvince: '',
    tencentCity: '',
    tencentCounty: '',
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
    const res = await deviceRequest('/api/network/status', { headers: { Accept: 'application/json' } });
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
        { ssid: DEMO_NETWORK.ssid, rssi: -48, secured: true },
        { ssid: DEMO_NETWORK.guest, rssi: -63, secured: false },
        { ssid: 'Demo-Network-01', rssi: -71, secured: true },
      ],
    };
  }
  const res = await deviceRequest('/api/network/scan', { headers: { Accept: 'application/json' } });
  if (!res.ok && res.status !== 202) throw new Error(`扫描失败（HTTP ${res.status}）`);
  return (await res.json()) as WifiScanResponse;
}

/**
 * payload 按 SSID 引用凭据，forceMock 为真时仅模拟密码是否存在，不存储密码原文。
 * 例如 updateWifi({ action: 'forget', ssid: 'Demo-Guest' }, true)。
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
      ip: selected ? DEMO_NETWORK.ip : '',
      rssi: selected ? -54 : 0,
      ssid: selected,
      hasPassword: Boolean(savedNetworks.find((item) => item.ssid === selected)?.hasPassword),
      showingQr: !selected,
    };
    return { ...mockNet };
  }
  const res = await deviceRequest('/api/network/wifi', {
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
  const res = await deviceRequest('/api/network/portal', {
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
    const res = await deviceRequest('/api/weather/config', { headers: { Accept: 'application/json' } });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    return (await res.json()) as WeatherConfigResponse;
  } catch {
    throw new Error('无法读取天气配置 /api/weather/config');
  }
}

export async function saveWeatherConfig(
  payload: WeatherUpdate,
  forceMock: boolean,
): Promise<WeatherConfigResponse> {
  // 固件按 UTF-8 字节分配空间；例如传 tencentCounty: '' 是清除，省略则保留。
  payload = { ...payload };
  for (const key of ['tencentProvince', 'tencentCity', 'tencentCounty'] as const) {
    const raw = payload[key];
    if (raw === undefined) continue;
    if (typeof raw !== 'string' || /[\x00-\x1f\x7f-\x9f]/.test(raw) || new TextEncoder().encode(raw.trim()).length > 63) {
      throw new Error('省、市、区县各限 63 字节，不能含控制字符');
    }
    payload[key] = raw.trim();
  }
  if (forceMock || isPreviewQueryEnabled()) {
    const tencentProvince = payload.tencentProvince ?? mockWeather.config.tencentProvince;
    const tencentCity = payload.tencentCity ?? mockWeather.config.tencentCity;
    if (payload.provider === 'tencent' && (!tencentProvince || !tencentCity)) throw new Error('请填写省份和城市');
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
      tencentProvince,
      tencentCity,
      tencentCounty: payload.tencentCounty ?? mockWeather.config.tencentCounty,
    };
    mockWeather.state.provider = payload.provider;
    mockWeather.state.cityName = payload.provider === 'tencent' ? mockWeather.config.tencentCounty || tencentCity : payload.cityName;
    mockWeather.state.updatedEpoch = Math.floor(Date.now() / 1000);
    return structuredClone(mockWeather);
  }
  const res = await deviceRequest('/api/weather/config', {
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
  const res = await deviceRequest('/api/weather/refresh', {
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
  const res = await deviceRequest('/api/weather/ca', {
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

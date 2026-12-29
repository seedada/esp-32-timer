/**
 * 功能：定义 Wi-Fi 扫码配网、NTP 校时与多源天气 API 数据契约及内置常用中国城市表。
 */
import type { WeatherIconId } from './ui';

export type WeatherProvider = 'openmeteo' | 'amap' | 'tencent';

export const WIFI_LIMIT = 5;

/** 保存沿用旧请求体；例如 { action: 'connect', ssid: 'Studio' } 只引用设备上的凭据。 */
export type WifiRequest =
  | { ssid: string; password: string; keepExistingPassword: boolean }
  | { ssid: string; action: 'connect' | 'forget' };

export interface NetworkStatus {
  configured: boolean;
  connected: boolean;
  apActive: boolean;
  showingQr: boolean;
  ntpConfigured: boolean;
  timeSynced: boolean;
  rssi: number;
  ssid: string;
  hasPassword: boolean;
  // 旧固件没有此字段，不能把缺失当成空列表并向它发送切换或删除请求。
  savedNetworks?: { ssid: string; hasPassword: boolean }[];
  ip: string;
  apSsid: string;
  apIp: string;
  qrPayload: string;
  localTime: string | null;
}

export interface WifiScanItem {
  ssid: string;
  rssi: number;
  secured: boolean;
}

export interface WifiScanResponse {
  scanning: boolean;
  networks: WifiScanItem[];
}

export interface WeatherConfig {
  provider: WeatherProvider;
  cityName: string;
  latitude: number;
  longitude: number;
  hasAmapKey: boolean;
  amapKeyMask: string;
  tencentProvince: string;
  tencentCity: string;
  tencentCounty: string;
  hasCustomCa: boolean;
  builtinRootCaCount: number;
}

/** 切换来源时省略腾讯地区字段以保留原值；例如 tencentCounty: '' 表示清除区县。 */
export interface WeatherUpdate extends Pick<WeatherConfig, 'provider' | 'cityName' | 'latitude' | 'longitude'> {
  amapKey?: string;
  clearAmapKey?: boolean;
  tencentProvince?: string;
  tencentCity?: string;
  tencentCounty?: string;
}

export interface WeatherForecastState {
  valid: boolean;
  dayLabel: string;
  icon: WeatherIconId;
  lowC: number;
  highC: number;
}

export interface WeatherState {
  valid: boolean;
  loading: boolean;
  provider: WeatherProvider;
  cityName: string;
  icon: WeatherIconId;
  tempC: number;
  hasHumidity: boolean;
  humidityPct: number;
  hasPressure: boolean;
  pressureKpa: number;
  description: string;
  windText: string;
  updatedEpoch: number;
  lastError: string;
  tlsErrorCode: number;
  usedCustomCa: boolean;
  forecast: WeatherForecastState[];
}

export interface WeatherConfigResponse {
  config: WeatherConfig;
  state: WeatherState;
}

export interface CityPreset {
  name: string;
  region?: string;
  lat: number;
  lon: number;
}

export interface CitySearchResult {
  name: string;
  detail: string;
  lat: number;
  lon: number;
  source: 'online' | 'builtin';
}

export const CITY_PRESETS: CityPreset[] = [
  { name: '北京', region: '直辖市', lat: 39.9042, lon: 116.4074 },
  { name: '上海', region: '直辖市', lat: 31.2304, lon: 121.4737 },
  { name: '广州', region: '广东', lat: 23.1291, lon: 113.2644 },
  { name: '深圳', region: '广东', lat: 22.5431, lon: 114.0579 },
  { name: '杭州', region: '浙江', lat: 30.2741, lon: 120.1551 },
  { name: '成都', region: '四川', lat: 30.5728, lon: 104.0668 },
  { name: '南京', region: '江苏', lat: 32.0603, lon: 118.7969 },
  { name: '武汉', region: '湖北', lat: 30.5928, lon: 114.3055 },
  { name: '西安', region: '陕西', lat: 34.3416, lon: 108.9398 },
  { name: '重庆', region: '直辖市', lat: 29.563, lon: 106.5516 },
  { name: '天津', region: '直辖市', lat: 39.3434, lon: 117.3616 },
  { name: '苏州', region: '江苏', lat: 31.2989, lon: 120.5853 },
  { name: '长沙', region: '湖南', lat: 28.2282, lon: 112.9388 },
  { name: '郑州', region: '河南', lat: 34.7466, lon: 113.6253 },
  { name: '青岛', region: '山东', lat: 36.0671, lon: 120.3826 },
  { name: '厦门', region: '福建', lat: 24.4798, lon: 118.0894 },
  { name: '宁波', region: '浙江', lat: 29.8683, lon: 121.544 },
  { name: '福州', region: '福建', lat: 26.0745, lon: 119.2965 },
  { name: '合肥', region: '安徽', lat: 31.8206, lon: 117.2272 },
  { name: '昆明', region: '云南', lat: 25.0389, lon: 102.7183 },
  { name: '柳州', region: '广西', lat: 24.3241, lon: 109.407 },
  { name: '南宁', region: '广西', lat: 22.817, lon: 108.3665 },
  { name: '桂林', region: '广西', lat: 25.2736, lon: 110.29 },
  { name: '北海', region: '广西', lat: 21.4812, lon: 109.1193 },
  { name: '沈阳', region: '辽宁', lat: 41.8057, lon: 123.4315 },
  { name: '大连', region: '辽宁', lat: 38.914, lon: 121.6147 },
  { name: '长春', region: '吉林', lat: 43.8171, lon: 125.3235 },
  { name: '哈尔滨', region: '黑龙江', lat: 45.8038, lon: 126.5349 },
  { name: '石家庄', region: '河北', lat: 38.0428, lon: 114.5149 },
  { name: '太原', region: '山西', lat: 37.8706, lon: 112.5489 },
  { name: '呼和浩特', region: '内蒙古', lat: 40.8427, lon: 111.7492 },
  { name: '济南', region: '山东', lat: 36.6512, lon: 117.1201 },
  { name: '烟台', region: '山东', lat: 37.4638, lon: 121.4479 },
  { name: '无锡', region: '江苏', lat: 31.4912, lon: 120.3119 },
  { name: '常州', region: '江苏', lat: 31.8112, lon: 119.9741 },
  { name: '徐州', region: '江苏', lat: 34.2044, lon: 117.2858 },
  { name: '扬州', region: '江苏', lat: 32.3942, lon: 119.4129 },
  { name: '温州', region: '浙江', lat: 27.9943, lon: 120.6994 },
  { name: '嘉兴', region: '浙江', lat: 30.7461, lon: 120.7555 },
  { name: '绍兴', region: '浙江', lat: 30.0303, lon: 120.5802 },
  { name: '泉州', region: '福建', lat: 24.8741, lon: 118.6757 },
  { name: '南昌', region: '江西', lat: 28.682, lon: 115.8579 },
  { name: '赣州', region: '江西', lat: 25.8318, lon: 114.9336 },
  { name: '洛阳', region: '河南', lat: 34.6197, lon: 112.454 },
  { name: '宜昌', region: '湖北', lat: 30.6919, lon: 111.2865 },
  { name: '珠海', region: '广东', lat: 22.271, lon: 113.5767 },
  { name: '佛山', region: '广东', lat: 23.0215, lon: 113.1214 },
  { name: '东莞', region: '广东', lat: 23.0205, lon: 113.7518 },
  { name: '中山', region: '广东', lat: 22.517, lon: 113.3926 },
  { name: '惠州', region: '广东', lat: 23.1118, lon: 114.4162 },
  { name: '汕头', region: '广东', lat: 23.3541, lon: 116.682 },
  { name: '海口', region: '海南', lat: 20.044, lon: 110.1999 },
  { name: '三亚', region: '海南', lat: 18.2528, lon: 109.512 },
  { name: '贵阳', region: '贵州', lat: 26.647, lon: 106.6302 },
  { name: '遵义', region: '贵州', lat: 27.7254, lon: 106.9273 },
  { name: '大理', region: '云南', lat: 25.6065, lon: 100.2676 },
  { name: '丽江', region: '云南', lat: 26.855, lon: 100.2277 },
  { name: '拉萨', region: '西藏', lat: 29.6525, lon: 91.1721 },
  { name: '兰州', region: '甘肃', lat: 36.0611, lon: 103.8343 },
  { name: '西宁', region: '青海', lat: 36.6171, lon: 101.7782 },
  { name: '银川', region: '宁夏', lat: 38.4872, lon: 106.2309 },
  { name: '乌鲁木齐', region: '新疆', lat: 43.8256, lon: 87.6168 },
  { name: '绵阳', region: '四川', lat: 31.4675, lon: 104.6791 },
  { name: '香港', region: '特别行政区', lat: 22.3193, lon: 114.1694 },
  { name: '澳门', region: '特别行政区', lat: 22.1987, lon: 113.5439 },
  { name: '台北', region: '台湾', lat: 25.033, lon: 121.5654 },
];

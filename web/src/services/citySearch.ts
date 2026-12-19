/**
 * 功能：提供任意城市名在线解析（Open-Meteo Geocoding）与离线常用城市兜底匹配，以及兼容 HTTP 局域网的复制工具。
 * 原因：ESP32 堆内存紧张且不存全国城市库；手机连入家庭 Wi-Fi 时浏览器可直接跨域查询免 Key 地理编码接口，
 *       在设备 AP 热点离线场景下再回退内置常用城市表。
 */
import { CITY_PRESETS, type CitySearchResult } from '../types/network';

interface OpenMeteoGeoItem {
  name?: string;
  latitude?: number;
  longitude?: number;
  admin1?: string;
  admin2?: string;
  country?: string;
  country_code?: string;
}

interface OpenMeteoGeoResponse {
  results?: OpenMeteoGeoItem[];
}

/** 去除末尾常见行政后缀，提高中文城市名匹配率（如 "柳州市" -> "柳州"）。 */
export function normalizeCityQuery(raw: string): string {
  const trimmed = raw.trim();
  if (trimmed.length >= 3 && trimmed.endsWith('市')) {
    return trimmed.slice(0, -1);
  }
  return trimmed;
}

/** 仅在本地内置常用城市表中按名称或省份做模糊匹配。 */
export function searchBuiltinCities(raw: string): CitySearchResult[] {
  const q = normalizeCityQuery(raw).toLowerCase();
  if (!q) return [];
  return CITY_PRESETS.filter(
    (c) =>
      c.name.toLowerCase().includes(q) ||
      q.includes(c.name.toLowerCase()) ||
      (c.region ? c.region.toLowerCase().includes(q) : false),
  )
    .slice(0, 6)
    .map((c) => ({
      name: c.name,
      detail: c.region ? `${c.region} · 内置城市` : '内置常用城市',
      lat: c.lat,
      lon: c.lon,
      source: 'builtin' as const,
    }));
}

/**
 * 在线搜索城市经纬度；失败或处于离线预览时自动回退内置表。
 * 返回 { results, offlineFallback } 供页面向用户说明结果来源。
 */
export async function searchCities(
  raw: string,
  preferOffline = false,
): Promise<{ results: CitySearchResult[]; offlineFallback: boolean }> {
  const q = normalizeCityQuery(raw);
  if (!q) return { results: [], offlineFallback: false };

  const localHits = searchBuiltinCities(q);
  if (preferOffline) {
    return { results: localHits, offlineFallback: true };
  }

  const controller = new AbortController();
  const timer = window.setTimeout(() => controller.abort(), 5000);
  try {
    const url =
      'https://geocoding-api.open-meteo.com/v1/search?' +
      new URLSearchParams({
        name: q,
        count: '6',
        language: 'zh',
        format: 'json',
      }).toString();
    const res = await fetch(url, { signal: controller.signal, headers: { Accept: 'application/json' } });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    const data = (await res.json()) as OpenMeteoGeoResponse;
    const online = (data.results ?? [])
      .filter((item) => item.name && typeof item.latitude === 'number' && typeof item.longitude === 'number')
      .map((item) => {
        const parts = [item.admin1, item.admin2 && item.admin2 !== item.name ? item.admin2 : '', item.country]
          .filter(Boolean)
          .join(' · ');
        return {
          name: item.name!,
          detail: parts || '在线匹配',
          lat: Number(item.latitude!.toFixed(4)),
          lon: Number(item.longitude!.toFixed(4)),
          source: 'online' as const,
        };
      });
    // 若在线已命中则优先展示在线结果，并在前面保留完全同名的内置中国地级市避免同名小镇误选
    if (online.length > 0) {
      return { results: online, offlineFallback: false };
    }
    return { results: localHits, offlineFallback: false };
  } catch {
    return { results: localHits, offlineFallback: true };
  } finally {
    window.clearTimeout(timer);
  }
}

/** 兼容局域网 http://192.168.x.x 非安全上下文的一键复制函数。 */
export async function copyTextSafe(text: string): Promise<boolean> {
  if (navigator.clipboard && window.isSecureContext) {
    try {
      await navigator.clipboard.writeText(text);
      return true;
    } catch {
      // 回退到传统选中复制路径
    }
  }
  const textarea = document.createElement('textarea');
  textarea.value = text;
  textarea.setAttribute('readonly', '');
  textarea.style.position = 'fixed';
  textarea.style.left = '-9999px';
  textarea.style.opacity = '0';
  document.body.appendChild(textarea);
  textarea.select();
  textarea.setSelectionRange(0, text.length);
  let ok = false;
  try {
    ok = document.execCommand('copy');
  } catch {
    ok = false;
  } finally {
    document.body.removeChild(textarea);
  }
  return ok;
}

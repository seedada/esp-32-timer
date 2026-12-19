/**
 * 功能：封装 /api/history/* 接口，在 ?preview=1 或本地开发无后端时提供完整演示样本。
 */
import type {
  HistoryCsvReadResponse,
  HistoryFilesResponse,
  HistorySamplePoint,
  HistoryStatus,
} from '../types/history';
import { isPreviewQueryEnabled } from './deviceApi';

let mockStatus: HistoryStatus = {
  writeEnabled: false,
  intervalSec: 600,
  probeOk: false,
  probeEpoch: 0,
  probeMsg: '尚未执行写入安全自检',
  writeFaulted: false,
  lastWriteError: '',
  lastWriteEpoch: 0,
  ramCount: 18,
  tfMounted: true,
  tfReadOnly: true,
  currentLogPath: '/clock_v2/log_202612.csv',
  currentLogBytes: 12480,
  maxFileBytes: 1048576,
};

function buildMockRamSamples(): HistorySamplePoint[] {
  const out: HistorySamplePoint[] = [];
  const base = Date.now() - 17 * 10 * 60 * 1000;
  for (let i = 0; i < 18; i++) {
    const d = new Date(base + i * 10 * 60 * 1000);
    const pad = (n: number) => String(n).padStart(2, '0');
    const time = `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}:00`;
    out.push({
      time,
      indoorC: Number((22.4 + Math.sin(i / 3) * 0.8).toFixed(1)),
      outdoorC: i === 10 ? null : Number((16.5 + Math.cos(i / 4) * 2.1).toFixed(1)),
      outdoorHum: i === 10 ? null : Math.round(62 + Math.sin(i / 2.5) * 9),
      pressureKpa: Number((101.25 + Math.cos(i / 5) * 0.22).toFixed(2)),
    });
  }
  return out;
}

const MOCK_V2_CSV = [
  'time,indoor_c,outdoor_c,outdoor_hum,pressure_kpa,weather',
  '2026-12-19 08:00:00,21.8,14.2,72,101.42,多云',
  '2026-12-19 09:00:00,22.1,15.6,68,101.40,晴',
  '2026-12-19 10:00:00,22.5,17.3,63,101.33,晴',
  '2026-12-19 11:00:00,23.0,18.8,59,101.24,晴',
  '2026-12-19 12:00:00,23.4,,,101.18,多云',
  '2026-12-19 13:00:00,23.6,19.4,57,101.15,多云',
].join('\n');

const MOCK_LEGACY_2025V_CSV = [
  '2025-11-12 08:00:00,20.2,1014.5',
  '2025-11-12 10:00:00,21.0,1014.1',
  '2025-11-12 12:00:00,22.3,1013.2',
  '2025-11-12 14:00:00,22.6,1012.8',
  '2025-11-12 16:00:00,21.9,1013.0',
].join('\n');

async function parseError(response: Response, fallback: string): Promise<Error> {
  try {
    const json = (await response.json()) as { error?: string };
    if (json.error) return new Error(json.error);
  } catch {
    // 忽略非 JSON 错误体
  }
  return new Error(`${fallback}（HTTP ${response.status}）`);
}

export async function loadHistoryStatus(forceMock = false): Promise<HistoryStatus> {
  if (forceMock || isPreviewQueryEnabled()) {
    return { ...mockStatus };
  }
  const res = await fetch('/api/history/status', { headers: { Accept: 'application/json' } });
  if (!res.ok) throw await parseError(res, '无法读取历史状态');
  return (await res.json()) as HistoryStatus;
}

export async function updateHistoryConfig(
  payload: { writeEnabled?: boolean; intervalSec?: number },
  forceMock = false,
): Promise<HistoryStatus> {
  if (forceMock || isPreviewQueryEnabled()) {
    if (payload.writeEnabled && !mockStatus.probeOk) {
      throw new Error('请先执行一次「写入安全自检」并通过校验');
    }
    mockStatus = {
      ...mockStatus,
      ...(payload.writeEnabled !== undefined ? { writeEnabled: payload.writeEnabled } : {}),
      ...(payload.intervalSec !== undefined ? { intervalSec: payload.intervalSec } : {}),
    };
    return { ...mockStatus };
  }
  const res = await fetch('/api/history/config', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Accept: 'application/json' },
    body: JSON.stringify(payload),
  });
  if (!res.ok) throw await parseError(res, '保存历史设置失败');
  return (await res.json()) as HistoryStatus;
}

export async function runHistoryProbe(forceMock = false): Promise<HistoryStatus> {
  if (forceMock || isPreviewQueryEnabled()) {
    mockStatus = {
      ...mockStatus,
      probeOk: true,
      probeEpoch: Math.floor(Date.now() / 1000),
      probeMsg: '写读校验通过（模拟）',
      writeFaulted: false,
      lastWriteError: '',
    };
    return { ...mockStatus };
  }
  const res = await fetch('/api/history/probe', { method: 'POST', headers: { Accept: 'application/json' } });
  if (!res.ok) throw await parseError(res, '写入安全自检失败');
  return (await res.json()) as HistoryStatus;
}

export async function loadHistoryRam(forceMock = false): Promise<HistorySamplePoint[]> {
  if (forceMock || isPreviewQueryEnabled()) {
    return buildMockRamSamples();
  }
  const res = await fetch('/api/history/ram', { headers: { Accept: 'application/json' } });
  if (!res.ok) throw await parseError(res, '读取内存记录失败');
  return (await res.json()) as HistorySamplePoint[];
}

export async function loadHistoryFiles(forceMock = false): Promise<HistoryFilesResponse> {
  if (forceMock || isPreviewQueryEnabled()) {
    return {
      mounted: true,
      files: [
        { path: 'clock_v2/log_202612.csv', name: 'log_202612.csv', sizeBytes: 12480, source: 'v2' },
        { path: '2025v.csv', name: '2025v.csv', sizeBytes: 84210, source: 'legacy' },
      ],
    };
  }
  const res = await fetch('/api/history/files', { headers: { Accept: 'application/json' } });
  if (!res.ok) throw await parseError(res, '读取 TF 文件列表失败');
  return (await res.json()) as HistoryFilesResponse;
}

export async function readHistoryCsv(
  path: string,
  begin: string,
  end: string,
  forceMock = false,
): Promise<HistoryCsvReadResponse> {
  if (forceMock || isPreviewQueryEnabled()) {
    if (path === '2025v.csv') {
      return { text: MOCK_LEGACY_2025V_CSV, totalBytes: 84210, truncated: true };
    }
    return { text: MOCK_V2_CSV, totalBytes: 12480, truncated: false };
  }
  const q = new URLSearchParams({ path });
  if (begin) q.set('begin', begin);
  if (end) q.set('end', end);
  const res = await fetch(`/api/history/read?${q.toString()}`, { headers: { Accept: 'text/plain' } });
  if (!res.ok) throw await parseError(res, '读取历史文件失败');
  const text = await res.text();
  return {
    text,
    totalBytes: Number(res.headers.get('X-History-Total-Bytes') ?? text.length),
    truncated: res.headers.get('X-History-Truncated') === '1',
  };
}

export function buildHistoryDownloadUrl(path: string): string {
  return `/api/history/download?path=${encodeURIComponent(path)}`;
}

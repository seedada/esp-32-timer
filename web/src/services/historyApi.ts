/** 设备历史记录与 TF 写入设置；预览不访问设备。 */
import type { HistorySamplePoint, HistoryStatus } from '../types/history';
import { deviceRequest } from './deviceRequest.ts';
import { historyColumns } from '../utils/csvParser';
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
  currentLogPath: `/clock_v2/day_${new Date().toISOString().slice(0, 10).replaceAll('-', '')}.csv`,
  currentLogBytes: 12480,
  maxFileBytes: 1048576,
};

async function parseError(response: Response, fallback: string): Promise<Error> {
  try {
    const json = (await response.json()) as { error?: string };
    if (json.error) return new Error(json.error);
  } catch {
    // 有些代理只返回 HTTP 状态码。
  }
  return new Error(`${fallback}（HTTP ${response.status}）`);
}

export async function loadHistoryStatus(forceMock = false): Promise<HistoryStatus> {
  if (forceMock || isPreviewQueryEnabled()) {
    return { ...mockStatus };
  }
  const res = await deviceRequest('/api/history/status', { headers: { Accept: 'application/json' } });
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
  const res = await deviceRequest('/api/history/config', {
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
  const res = await deviceRequest('/api/history/probe', { method: 'POST', headers: { Accept: 'application/json' } });
  if (!res.ok) throw await parseError(res, '写入安全自检失败');
  return (await res.json()) as HistoryStatus;
}

interface LogFile {
  rows: HistorySamplePoint[];
  columns?: ReturnType<typeof historyColumns>;
  offset: number;
  missing?: boolean;
  active?: boolean;
}

/** 每个历史页独享缓存，如 historyCache()；卸载页面后不跨设备复用记录。 */
export function historyCache() { return new Map<string, LogFile>(); }

/** path 是卡内路径，previous 为上次完整读取的结果。例：readChunks('w.csv', signal)。
 * 先收集新增行，全部分块成功后才推进字节偏移，失败或切换日期时不会污染旧记录。 */
async function readChunks(path: string, signal: AbortSignal, previous?: LogFile): Promise<LogFile> {
  const decoder = new TextDecoder();
  const rows: HistorySamplePoint[] = [];
  let columns = previous?.columns;
  let tail = '';
  let offset = previous?.offset ?? 0;
  let size = offset;
  do {
    signal.throwIfAborted();
    const response = await deviceRequest(`/api/history/chunk?path=${path}&offset=${offset}`, { signal, cache: 'no-store' });
    if (response.status === 400 && previous && offset) return readChunks(path, signal);
    if (response.status === 404 && !offset) return { rows, offset: 0, missing: true };
    if (!response.ok) throw await parseError(response, '读取历史文件失败');
    const next = Number(response.headers.get('X-Next-Offset') || NaN);
    const bytes = await response.arrayBuffer();
    signal.throwIfAborted();
    if (next !== 0 && (!bytes.byteLength || next !== offset + bytes.byteLength)) {
      throw new Error('历史文件分段偏移异常');
    }
    size += bytes.byteLength;
    const lines = (tail + decoder.decode(bytes, { stream: next !== 0 })).split('\n');
    tail = next ? lines.pop()! : '';
    if (tail.length > 65536) throw Error('CSV 行过长');
    for (const raw of lines) {
      const line = raw.trim();
      if (!line) continue;
      columns ??= historyColumns(path, line);
      if (columns.format === 'unrecognized') return { rows, columns, offset: 0 };
      const row = columns.parse(line);
      if (row) rows.push(row);
    }
    offset = next;
  } while (offset);
  return { rows: previous ? previous.rows.concat(rows) : rows, columns, offset: size };
}

const dayMs = 86400000;

/** 用日期作为波动的起点，重叠查询的预览曲线应一致。例：previewDay(Date.parse('2026-01-01'))。 */
function previewDay(day: number): HistorySamplePoint[] {
  const rows: HistorySamplePoint[] = [];
  const elapsed = (Date.now() + 8 * 3600000 - day) / 60000;
  for (let minute = 0; minute < 1440 && minute <= elapsed; minute += 10) {
    const t = day / dayMs + minute / 1440;
    const heat = Math.sin((t - 0.36) * 2 * Math.PI);
    const drift = Math.sin(t * 1.3) + Math.cos(t * 27) * 0.2;
    const offline = minute >= 440 && minute < 480;
    rows.push({
      time: new Date(day + minute * 60000).toISOString().slice(0, 19).replace('T', ' '),
      indoorC: +(22 + heat + drift).toFixed(1),
      indoorHum: Math.round(54 - heat * 5 + drift * 3),
      outdoorC: offline ? null : +(17 + heat * 6 + drift * 2).toFixed(1),
      outdoorHum: offline ? null : Math.round(65 - heat * 15 + drift * 4),
      pressureKpa: +(101 + Math.sin(t * 2.3) * 0.7).toFixed(2),
    });
  }
  return rows;
}

/**
 * begin、end 为设备日历日期（含首尾）；isMock 只生成预览，mounted 决定是否读卡。
 * 切换区间时取消旧 signal，例如 historyRange('2026-01-01', '2026-01-02', false, true, controller.signal)。
 */
export async function historyRange(
  begin: string, end: string, isMock: boolean, mounted: boolean, signal: AbortSignal, cache = historyCache(),
) {
  signal.throwIfAborted();
  const start = Date.parse(begin), finish = Date.parse(end);
  if (!(start <= finish) || new Date(start).toISOString().slice(0, 10) !== begin ||
      new Date(finish).toISOString().slice(0, 10) !== end) throw new Error('日期范围无效');
  const samples = new Map<string, HistorySamplePoint>();
  function merge(row: HistorySamplePoint) {
    const match = /^(\d{4})[-/]?(\d{1,2})[-/]?(\d{1,2})[ T](\d{1,2}):(\d{2})(?::(\d{2}))?$/.exec(row.time);
    if (!match) return;
    const [, year, month, day, hour, minute, second = '00'] = match;
    const date = `${year}-${month.padStart(2, '0')}-${day.padStart(2, '0')}`;
    if (date < begin || date > end) return;
    const time = `${date} ${hour.padStart(2, '0')}:${minute}:${second}`;
    // 新记录先到；缺测不覆盖已有读数，0℃ 也不能当作缺测。
    const old = samples.get(time);
    samples.set(time, {
      time,
      indoorC: old?.indoorC ?? row.indoorC ?? null,
      indoorHum: old?.indoorHum ?? row.indoorHum ?? null,
      outdoorC: old?.outdoorC ?? row.outdoorC ?? null,
      outdoorHum: old?.outdoorHum ?? row.outdoorHum ?? null,
      pressureKpa: old?.pressureKpa ?? row.pressureKpa ?? null,
    });
  }
  const mock = isMock || isPreviewQueryEnabled();
  if (mock || !mounted) cache.clear();
  const failed: string[] = [], unknown: string[] = [];
  let failure: unknown;
  // 取消代表用户已切换日期，不能把它当作文件故障继续读卡。
  async function source(name: string, read: () => Promise<void>) {
    try { await read(); } catch (e) {
      signal.throwIfAborted();
      if (e instanceof Error && e.name === 'AbortError') throw e;
      failure ??= e;
      failed.push(name);
    }
  }
  if (!mock) await source('内存', async () => {
    const response = await deviceRequest('/api/history/ram', { signal });
    if (!response.ok) throw await parseError(response, '读取内存记录失败');
    for (const row of await response.json()) merge(row);
  });
  const today = new Date(Date.now()+28800000).toISOString().slice(0,10);
  async function file(path: string, active = false) {
    let log = cache.get(path);
    // 昨天的日文件跨零点后再补读一次，避免漏掉上次刷新至午夜之间的记录。
    if (!log || active || log.active) await source(path, async () => {
      const next = await readChunks(path, signal, log);
      signal.throwIfAborted();
      next.active = active;
      cache.set(path, next);
      log = next;
    });
    if (log?.columns?.format === 'unrecognized') unknown.push(path);
    else log?.rows.forEach(merge);
  }
  const months = new Set<string>();
  for (let day = start; day <= finish && (mock || mounted); day += dayMs) {
    if (mock) {
      previewDay(day).forEach(merge);
    } else {
      const date = new Date(day).toISOString().slice(0, 10);
      const digits = date.replaceAll('-', '');
      await file(`clock_v2/day_${digits}.csv`, date >= today);
      months.add(`clock_v2/log_${digits.slice(0, 6)}.csv`);
    }
  }
  if (mounted && !mock) {
    for (const path of [...months, 'w.csv', 't.csv', '2025v.csv']) await file(path);
  }
  signal.throwIfAborted();
  if (failure && !samples.size && !unknown.length) throw failure;
  const rows = [...samples.values()].sort((a, b) => a.time.localeCompare(b.time));
  return { rows, failed, unknown };
}

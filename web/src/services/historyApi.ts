/** 设备历史记录与 TF 写入设置；预览不访问设备。 */
import type { HistorySamplePoint, HistorySnapshot, HistoryStatus, RangeStatus } from '../types/history';
import { deviceRequest } from './deviceRequest.ts';
import { check, decodeHistory } from '../utils/historyCodec';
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

const dayMs = 86400000;
const zone = 28800000;

/** 用日期作为波动的起点，重叠查询的预览曲线应一致。例：previewDay(Date.parse('2026-01-01'))。 */
function previewDay(day: number): HistorySamplePoint[] {
  const rows: HistorySamplePoint[] = [];
  const elapsed = (Date.now() + zone - day) / 60000;
  for (let minute = 0; minute < 1440 && minute <= elapsed; minute += 10) {
    const t = day / dayMs + minute / 1440;
    const heat = Math.sin((t - 0.36) * 2 * Math.PI);
    const drift = Math.sin(t * 1.3) + Math.cos(t * 27) * 0.2;
    const offline = minute >= 440 && minute < 480;
    rows.push({
      time: day + minute * 60000 - zone, key: `${day}.${minute}`,
      indoorC: +(22 + heat + drift).toFixed(1),
      indoorHum: Math.round(54 - heat * 5 + drift * 3),
      outdoorC: offline ? null : +(17 + heat * 6 + drift * 2).toFixed(1),
      outdoorHum: offline ? null : Math.round(65 - heat * 15 + drift * 4),
      pressureKpa: +(101 + Math.sin(t * 2.3) * 0.7).toFixed(2),
    });
  }
  return rows;
}

// 同秒跨包时先排 TF 再排 RAM，不能依赖响应抵达顺序或按字符串比较条号（10 会排到 2 前）。
function chronological(a: HistorySamplePoint, b: HistorySamplePoint) {
  return a.time - b.time || Number(a.key.startsWith('ram.')) - Number(b.key.startsWith('ram.')) ||
    +a.key.slice(a.key.lastIndexOf('.') + 1) - +b.key.slice(b.key.lastIndexOf('.') + 1);
}

/** begin、end 是北京时间日期（含首尾）。例如 historyRange('2024-01-01','2024-01-01',false,signal)。
 * previous 只能来自上一次成功返回；first 只供首屏展示，不允许将中间结果作为增量基线。 */
export async function historyRange(begin: string, end: string, mock: boolean, signal: AbortSignal,
  previous?: HistorySnapshot, first?: (rows: HistorySamplePoint[], status: RangeStatus) => void,
): Promise<HistorySnapshot> {
  signal.throwIfAborted();
  const start = Date.parse(begin), finish = Date.parse(end);
  if (!(start >= 0 && start <= finish && end < '2038' && finish - start <= 30 * dayMs) || new Date(start).toISOString().slice(0, 10) !== begin ||
      new Date(finish).toISOString().slice(0, 10) !== end) throw Error('请选择起止有序、最多 31 天的日期范围');
  if (mock || isPreviewQueryEnabled()) {
    const rows: HistorySamplePoint[] = [];
    for (let day = start; day <= finish; day += dayMs) rows.push(...previewDay(day));
    return { rows, version: '', status: { ...mockStatus } };
  }
  const from = begin.replaceAll('-', ''), to = end.replaceAll('-', '');
  const prefix = `${from}.${to}.`;
  const url = `/api/history/range?begin=${from}&end=${to}`;
  if (!previous?.version.startsWith(prefix)) previous = undefined;
  const dates = new Map<number, number>();
  for (let d = start; d <= finish; d += dayMs) {
    dates.set(+new Date(d).toISOString().slice(0, 10).replaceAll('-', ''), d / dayMs);
  }

  // 409 后必须丢弃整批记录，不能把两个快照的同一日拼在一起。
  for (let retry = 0; ; retry++) {
    const rows: HistorySamplePoint[] = [];
    const lengths = new Map<number, number>();
    let cursor: string | null = null, version = '', status!: RangeStatus;
    let day = finish / dayMs, remaining = 65537;
    let delta = false;
    do {
      const suffix: string = cursor ? `&cursor=${cursor}` : previous ? `&version=${previous.version}` : '';
      const res = await deviceRequest(url + suffix, { signal });
      signal.throwIfAborted();
      if (res.status === 409 && !retry) { previous = undefined; break; }
      if (!res.ok) throw await parseError(res, '读取历史记录失败');
      const buffer = await res.arrayBuffer();
      signal.throwIfAborted();
      const { packet, rows: batch } = decodeHistory(buffer, dates);
      const { mode, segments, next } = packet;
      if (!cursor) {
        ({ version, status } = packet);
        check(typeof version === 'string' && version.startsWith(prefix) && version.split('.').length === 6 &&
          version.split('.').every(v => /^(0|[1-9]\d{0,9})$/.test(v) && +v <= 4294967295));
        check(status && Number.isSafeInteger(status.intervalSec) && status.intervalSec > 0 &&
          typeof status.lastWriteError === 'string' && [status.tfMounted,status.writeEnabled,status.writeFaulted].every(v => typeof v === 'boolean'));
        if (mode === 'same') {
          check(previous?.version === version && !segments.length && next === null);
          return { ...previous, status };
        }
        delta = mode === 'delta';
        if (delta) {
          check(previous && next === null);
          const old = previous.version.split('.'), current = version.split('.');
          check(old[2] === current[2] && old[3] === current[3] && old[5] === current[5] && +current[4] > +old[4]);
          for (const row of previous.rows) if (row.key.startsWith('tf.')) {
            const date = +row.key.slice(3, 11);
            lengths.set(date, (lengths.get(date) ?? 0) + 1);
            rows.push(row);
          }
        } else check(mode === 'full');
      } else check(packet.version === version && mode === (delta ? 'delta' : 'full'));

      // 全量按日期和条号倒着取，每段必须接上前包未读的前缀；增量则从缓存末尾顺序追加。
      let boundary = day, pending = remaining;
      for (const [source,date,pos,count] of segments) {
        if (source === 'ram') { check(!cursor); continue; }
        if (delta) {
          check(pos === (lengths.get(date) ?? 0));
          lengths.set(date, pos + count);
        } else {
          const ordinal = dates.get(date)!;
          check(ordinal <= boundary && (pending === 65537 || (ordinal === boundary ? pos + count === pending : pending === 0)));
          boundary = ordinal;
          pending = pos;
        }
      }
      rows.push(...batch);
      if (next === null) {
        check(!pending || pending === 65537);
        return { version, status, rows: rows.sort(chronological) };
      }
      check(typeof next === 'string');
      const [d, n] = next.split('.').slice(6).map(Number);
      check(Number.isInteger(d) && Number.isInteger(n) && next === `${version}.${d}.${n}`);
      check(d >= start / dayMs && n > 0 && n <= 65537 && (d < day || (d === day && n < remaining)));
      check(pending && pending !== 65537 ? d === boundary && n === pending : d < boundary && n === 65537);
      day = d;
      remaining = n;
      if (!cursor && !previous) first?.(rows.sort(chronological).slice(-20), status);
      cursor = next;
    } while (cursor);
  }
}

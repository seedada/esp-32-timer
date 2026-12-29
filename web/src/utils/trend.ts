import type { HistorySamplePoint } from '../types/history';

export type Field = Exclude<keyof HistorySamplePoint, 'time'>;

/**
 * 将按时间升序的 rows 按指标 key 汇总。step 是分桶毫秒数，0 保留原始点。
 * 例：trend(rows, 'indoorHum', 3600000)。缺测不参与统计，避免断网被画成 0%。
 * 设备时间没有时区，借 UTC 坐标保持本地钟面刻度，不受浏览器夏令时影响。
 */
export function trend(rows: HistorySamplePoint[], key: Field, step: number) {
  const points: [number, number | null][] = [];
  let sum = 0, count = 0, min = Infinity, max = -Infinity;
  let n = 0, subtotal = 0;
  for (const row of rows) {
    const stamp = Date.parse(row.time.replace(' ', 'T') + 'Z');
    if (!Number.isFinite(stamp)) continue;
    const t = step ? stamp - stamp % step : stamp;
    if (!step || points.at(-1)?.[0] !== t) {
      points.push([t, null]);
      subtotal = n = 0;
    }
    const v = row[key];
    if (v == null || !Number.isFinite(v)) continue;
    min = Math.min(min, v);
    max = Math.max(max, v);
    sum += v;
    count++;
    subtotal += v;
    points[points.length - 1][1] = subtotal / ++n;
  }
  return { points: count ? points : [], min, max, avg: sum / count };
}

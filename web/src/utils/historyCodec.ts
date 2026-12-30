import type { HistorySamplePoint, RangeStatus } from '../types/history';

interface Packet {
  version: string;
  status: RangeStatus;
  mode: 'full' | 'same' | 'delta';
  segments: ['ram' | 'tf', number, number, number][];
  error: string;
  next: string | null;
}

export function check(valid: unknown): asserts valid {
  if (!valid) throw Error('历史记录校验失败');
}

/** offset 指向一条记录的首字节，例如 sample(view, 2 + jsonBytes, 'tf.20240101.0')。
 * CRC 只覆盖前 14 字节；有符号缺测值必须在缩放之前判断，避免误报低温。 */
function sample(view: DataView, offset: number, key: string): HistorySamplePoint {
  let crc = 65535;
  for (let i = 0; i < 14; i++) {
    crc ^= view.getUint8(offset + i) << 8;
    for (let j = 0; j < 8; j++) crc = (crc << 1) ^ (crc & 32768 ? 0x1021 : 0);
  }
  check((crc & 65535) === view.getUint16(offset + 14, true));
  function reading(i: number) {
    const value = view.getInt16(offset + i, true);
    return value === -32768 ? null : value / (i === 12 ? 100 : 10);
  }
  return { time: view.getUint32(offset, true) * 1000, key, indoorC: reading(4), indoorHum: reading(6),
    outdoorC: reading(8), outdoorHum: reading(10), pressureKpa: reading(12) };
}

/** 例：decodeHistory(buffer, dates)，dates 将区间内的年月日映射为北京时间日序号。
 * full 从 TF 倒序分包；delta 连同 RAM 均取自 144 条环形缓冲，不受单次读卡天数限制。 */
export function decodeHistory(buffer: ArrayBuffer, dates: Map<number, number>) {
  const view = new DataView(buffer);
  const size = view.getUint16(0, true);
  let offset = size + 2;
  check(offset <= buffer.byteLength && buffer.byteLength - offset <= 8192);
  const packet: Packet = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(new Uint8Array(buffer, 2, size)));
  const { mode, segments, error } = packet;
  check(Array.isArray(segments) && typeof error === 'string');
  if (error) throw Error(error);
  const rows: HistorySamplePoint[] = [];
  const tfDays = new Set<number>();
  const ram = new Set<number>();
  for (const segment of segments) {
    check(Array.isArray(segment) && segment.length === 4);
    const [source, date, pos, count] = segment;
    const ordinal = dates.get(date);
    check(ordinal !== undefined && Number.isSafeInteger(pos) && pos >= 0 && Number.isSafeInteger(count) &&
      count > 0 && offset + count * 16 <= buffer.byteLength);
    if (source === 'tf') check(pos + count <= 65536 && (mode === 'delta' || tfDays.add(date).size <= 4));
    else check(source === 'ram' && pos + count <= 4294967296);
    for (let i = 0; i < count; i++, offset += 16) {
      if (source === 'ram') check(!ram.has(pos + i) && ram.add(pos + i).size <= 144);
      const row = sample(view, offset, `${source}.${date}.${pos + i}`);
      check(Math.floor((row.time + 28800000) / 86400000) === ordinal);
      rows.push(row);
    }
  }
  check(offset === buffer.byteLength && (mode !== 'delta' || rows.length <= 144));
  return { packet, rows };
}

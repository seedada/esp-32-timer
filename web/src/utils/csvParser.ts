/** 浏览器逐行识别历史列，避免让无 PSRAM 的设备解析整份 CSV。 */
import type { CsvFormatKind, HistorySamplePoint, ParsedHistoryCsv } from '../types/history';

function splitCsvLine(line: string): string[] {
  const result: string[] = [];
  let cur = '';
  let inQuotes = false;
  for (const ch of line) {
    if (ch === '"') {
      inQuotes = !inQuotes;
    } else if (ch === ',' && !inQuotes) {
      result.push(cur.trim());
      cur = '';
    } else {
      cur += ch;
    }
  }
  result.push(cur.trim());
  return result;
}

function toNum(raw: string | undefined): number | null {
  if (!raw) return null;
  const n = Number(raw);
  return Number.isFinite(n) ? n : null;
}

const datePrefix = /^\d{4}[-/]?\d{1,2}[-/]?\d{1,2}/;

/**
 * 每份文件只确定一次列序，分段后仍沿用首行表头。source 是卡内路径，first 是首个非空行。
 * 例如 historyColumns('t.csv', first).parse(line)；不明列序不参与自动查询。
 */
export function historyColumns(source: string, first: string) {
  const cells = splitCsvLine(first);
  const headers = datePrefix.test(cells[0]) ? [] : cells;
  const lower = headers.map(h => h.toLowerCase());
  const index = (pattern: RegExp) => lower.findIndex(h => pattern.test(h));
  let time = index(/time|date|时间|日期/);
  let indoorC = index(/(indoor|室内).*(temp|_c|温度)/);
  let indoorHum = index(/(indoor|室内).*(hum|湿度)/);
  let outdoorC = index(/(outdoor|室外).*(temp|_c|温度)/);
  let outdoorHum = index(/(outdoor|室外).*(hum|湿度)/);
  let pressure = index(/press|kpa|hpa|气压/);
  let format: CsvFormatKind = 'unrecognized';
  const name = source.toLowerCase().split('/').pop();
  if (name !== '2025v.csv') {
    if (indoorC < 0) indoorC = index(/^(temp|温度)/);
    if (outdoorHum < 0) outdoorHum = index(/^(hum|湿度)/);
  }
  if (time >= 0 && Math.max(indoorC, indoorHum, outdoorC, outdoorHum, pressure) >= 0) {
    format = lower.includes('indoor_c') && lower.includes('pressure_kpa') ? 'v2' : 'header_matched';
  } else if (name === 'w.csv' || (!name && cells.length === 7)) {
    [time, outdoorC, outdoorHum, indoorC, indoorHum, pressure] = [0, 2, 3, 4, 5, 6];
    format = 'legacy_w';
  } else if (name === 't.csv' || (!name && cells.length === 6 && !cells[2])) {
    [time, outdoorC, outdoorHum, indoorC, indoorHum, pressure] = [0, -1, -1, 3, 4, 5];
    format = 'legacy_t';
  }

  const warnings: string[] = [];
  function parse(line: string): HistorySamplePoint | null {
    if (format === 'unrecognized') return null;
    const c = splitCsvLine(line);
    if (!datePrefix.test(c[time])) return null;
    let pressureKpa = toNum(c[pressure]);
    if (pressureKpa !== null && (lower[pressure]?.includes('hpa') || (pressureKpa >= 800 && pressureKpa <= 1200))) {
      pressureKpa = Math.round(pressureKpa * 10) / 100;
      if (!warnings.length) warnings.push('气压已从 hPa 换算为 kPa');
    }
    return {
      time: c[time], indoorC: toNum(c[indoorC]), indoorHum: toNum(c[indoorHum]),
      outdoorC: toNum(c[outdoorC]), outdoorHum: toNum(c[outdoorHum]), pressureKpa,
    };
  }
  return { format, headers, parse, warnings };
}

/**
 * 仅供单独解析旧文本时查看推测结果，不把猜测列带入区间统计。
 * text 为完整 CSV，sourceHint 为可选文件名，例如 parseHistoryCsv(text, '2025v.csv')。
 */
export function parseHistoryCsv(text: string, sourceHint = ''): ParsedHistoryCsv {
  const lines = text.split('\n').map(line => line.trim()).filter(Boolean);
  const rawPreviewLines = lines.slice(0, 10);
  let columns = historyColumns(sourceHint, lines[0] ?? '');
  let format: CsvFormatKind = columns.format;
  const { headers } = columns;
  const rows: HistorySamplePoint[] = [];
  if (format === 'unrecognized' && !headers.length && lines.length) {
    const samples = lines.map(splitCsvLine).filter(c => datePrefix.test(c[0]));
    let temp = -1, pressure = -1, humidity = -1;
    for (let col = 1; col < samples[0]?.length; col++) {
      const values = samples.map(c => toNum(c[col])).filter((n): n is number => n !== null);
      if (!values.length) continue;
      const avg = values.reduce((a, b) => a + b) / values.length;
      if (pressure < 0 && ((avg >= 80 && avg <= 115) || (avg >= 800 && avg <= 1150))) pressure = col;
      else if (temp < 0 && avg >= -40 && avg <= 60) temp = col;
      else if (humidity < 0 && avg >= 0 && avg <= 100) humidity = col;
    }
    if (Math.max(temp, pressure, humidity) >= 0) {
      format = 'heuristic';
      const guessedColumns = samples[0].map((_, i) => i === 0 ? 'time' : i === temp ? 'indoor_c' :
        i === pressure ? 'pressure_kpa' : i === humidity ? 'outdoor_hum' : '');
      columns = historyColumns('', guessedColumns.join(','));
    }
  }
  for (const line of lines) {
    const row = columns.parse(line);
    if (row) rows.push(row);
  }
  return { format, guessed: format === 'header_matched' || format === 'heuristic', headers, rows, rawPreviewLines, warnings: columns.warnings };
}

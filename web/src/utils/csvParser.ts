/**
 * 功能：在浏览器端智能识别新版 log_YYYYMM.csv、原厂 t.csv / w.csv 与未知旧 CSV（如 2025v.csv）。
 * 原因：避免在无 PSRAM 的 ESP32 上解析未知格式大文本导致堆内存抖动或卡死时钟显示。
 */
import type { HistorySamplePoint, ParsedHistoryCsv } from '../types/history';

function splitCsvLine(line: string): string[] {
  const result: string[] = [];
  let cur = '';
  let inQuotes = false;
  for (let i = 0; i < line.length; i++) {
    const ch = line[i];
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
  const cleaned = raw.trim();
  if (cleaned === '') return null;
  const n = Number(cleaned);
  return Number.isFinite(n) ? n : null;
}

function looksLikeTime(raw: string | undefined): boolean {
  if (!raw) return false;
  const s = raw.replace(/^\uFEFF/, '').trim();
  return /^\d{4}[-/]\d{1,2}[-/]\d{1,2}/.test(s) || /^\d{8}\b/.test(s);
}

function hasHeaderKeywords(cells: string[]): boolean {
  return cells.some((c) => /[a-zA-Z\u4e00-\u9fa5]/.test(c));
}

function normalizePressure(values: Array<number | null>): {
  values: Array<number | null>;
  converted: boolean;
} {
  const valid = values.filter((v): v is number => v !== null);
  if (valid.length === 0) return { values, converted: false };
  const hpaCount = valid.filter((v) => v >= 800 && v <= 1200).length;
  if (hpaCount >= Math.ceil(valid.length * 0.6)) {
    return {
      values: values.map((v) => (v === null ? null : Math.round(v * 10) / 100)),
      converted: true,
    };
  }
  return { values, converted: false };
}

function applyPressureNorm(rows: HistorySamplePoint[], warnings: string[]): void {
  const { values, converted } = normalizePressure(rows.map((r) => r.pressureKpa));
  if (converted) {
    for (let i = 0; i < rows.length; i++) {
      rows[i].pressureKpa = values[i];
    }
    warnings.push('检测到气压数值在 hPa 区间，已自动除以 10 换算为 kPa');
  }
}

export function parseHistoryCsv(text: string, sourceHint = ''): ParsedHistoryCsv {
  const cleanText = text.replace(/^\uFEFF/, '');
  const lines = cleanText
    .split(/\r?\n/)
    .map((l) => l.trim())
    .filter((l) => l.length > 0);
  const rawPreviewLines = lines.slice(0, 10);
  const warnings: string[] = [];

  if (lines.length === 0) {
    return { format: 'unrecognized', guessed: false, headers: [], rows: [], rawPreviewLines, warnings: ['文件内容为空'] };
  }

  const firstCells = splitCsvLine(lines[0]);
  const firstIsHeader = !looksLikeTime(firstCells[0]) && hasHeaderKeywords(firstCells);

  // 1. 新版 clock_v2 标准表头
  if (firstIsHeader) {
    const lower = firstCells.map((h) => h.toLowerCase());
    const idxTime = lower.findIndex((h) => h.includes('time') || h.includes('date') || h.includes('时间') || h.includes('日期'));
    const idxInT = lower.findIndex((h) => (h.includes('indoor') || h.includes('室内')) && (h.includes('temp') || h.includes('_c') || h.includes('温度') || h === 'indoor_c'));
    const idxOutT = lower.findIndex((h) => (h.includes('outdoor') || h.includes('室外')) && (h.includes('temp') || h.includes('_c') || h.includes('温度') || h === 'outdoor_c'));
    const idxOutH = lower.findIndex((h) => (h.includes('outdoor') || h.includes('out') || h.includes('室外') || h.includes('hum') || h.includes('湿度')) && (h.includes('hum') || h.includes('湿度')) && !h.includes('indoor') && !h.includes('室内'));
    const idxPres = lower.findIndex((h) => h.includes('press') || h.includes('kpa') || h.includes('hpa') || h.includes('气压'));
    const isExactV2 = lower.includes('indoor_c') && lower.includes('pressure_kpa');

    const rows: HistorySamplePoint[] = [];
    let resolvedInT = idxInT;
    if (resolvedInT < 0) {
      // 通用表头里只有一列“温度/temp”时默认视为室内温度并提示
      resolvedInT = lower.findIndex((h) => (h.includes('temp') || h.includes('温度')) && !h.includes('out') && !h.includes('室外'));
    }

    if (idxTime >= 0 && (resolvedInT >= 0 || idxOutT >= 0 || idxOutH >= 0 || idxPres >= 0)) {
      for (let i = 1; i < lines.length; i++) {
        const c = splitCsvLine(lines[i]);
        if (!c[idxTime]) continue;
        rows.push({
          time: c[idxTime],
          indoorC: resolvedInT >= 0 ? toNum(c[resolvedInT]) : null,
          outdoorC: idxOutT >= 0 ? toNum(c[idxOutT]) : null,
          outdoorHum: idxOutH >= 0 ? toNum(c[idxOutH]) : null,
          pressureKpa: idxPres >= 0 ? toNum(c[idxPres]) : null,
        });
      }
      applyPressureNorm(rows, warnings);
      return {
        format: isExactV2 ? 'v2' : 'header_matched',
        guessed: !isExactV2,
        headers: firstCells,
        rows,
        rawPreviewLines,
        warnings,
      };
    }
  }

  // 2. 无表头原厂 w.csv（7 列：time,loc,outT,outH,inT,inH,inP）或 t.csv（6 列：time,loc,,inT,inH,inP）
  const dataLines = firstIsHeader ? lines.slice(1) : lines;
  const timeRows = dataLines.map(splitCsvLine).filter((c) => looksLikeTime(c[0]));
  if (timeRows.length === 0) {
    return {
      format: 'unrecognized',
      guessed: false,
      headers: firstIsHeader ? firstCells : [],
      rows: [],
      rawPreviewLines,
      warnings: ['未识别到标准时间列，请切换到「原始前 10 行」或下载文件查看'],
    };
  }

  const hintLower = sourceHint.toLowerCase();
  const maxCols = Math.max(...timeRows.map((c) => c.length));
  const looksLegacyW =
    hintLower.endsWith('w.csv') || (maxCols >= 7 && timeRows.some((c) => toNum(c[2]) !== null || toNum(c[3]) !== null));
  const looksLegacyT =
    !looksLegacyW &&
    (hintLower.endsWith('t.csv') || (maxCols === 6 && timeRows.every((c) => (c[2] ?? '') === '')));

  if (looksLegacyW) {
    const rows: HistorySamplePoint[] = timeRows.map((c) => ({
      time: c[0],
      outdoorC: toNum(c[2]),
      outdoorHum: toNum(c[3]),
      indoorC: toNum(c[4]),
      pressureKpa: toNum(c[6]),
    }));
    applyPressureNorm(rows, warnings);
    return { format: 'legacy_w', guessed: false, headers: [], rows, rawPreviewLines, warnings };
  }

  if (looksLegacyT) {
    const rows: HistorySamplePoint[] = timeRows.map((c) => ({
      time: c[0],
      indoorC: toNum(c[3]),
      outdoorC: null,
      outdoorHum: null,
      pressureKpa: toNum(c[5]),
    }));
    applyPressureNorm(rows, warnings);
    return { format: 'legacy_t', guessed: false, headers: [], rows, rawPreviewLines, warnings };
  }

  // 3. 未知无表头 CSV（如 2025v.csv）：根据数值范围启发式推测列含义
  let tempIdx = -1;
  let presIdx = -1;
  let humIdx = -1;
  for (let col = 1; col < maxCols; col++) {
    const nums = timeRows.map((c) => toNum(c[col])).filter((v): v is number => v !== null);
    if (nums.length === 0) continue;
    const avg = nums.reduce((a, b) => a + b, 0) / nums.length;
    if (presIdx < 0 && ((avg >= 80 && avg <= 115) || (avg >= 800 && avg <= 1150))) {
      presIdx = col;
    } else if (tempIdx < 0 && avg >= -40 && avg <= 60) {
      tempIdx = col;
    } else if (humIdx < 0 && avg >= 0 && avg <= 100) {
      humIdx = col;
    }
  }

  if (tempIdx < 0 && presIdx < 0 && humIdx < 0) {
    return {
      format: 'unrecognized',
      guessed: false,
      headers: firstIsHeader ? firstCells : [],
      rows: [],
      rawPreviewLines,
      warnings: ['未识别到可用温压数值列，请下载原文件核对'],
    };
  }

  const rows: HistorySamplePoint[] = timeRows.map((c) => ({
    time: c[0],
    indoorC: tempIdx >= 0 ? toNum(c[tempIdx]) : null,
    outdoorC: null,
    outdoorHum: humIdx >= 0 ? toNum(c[humIdx]) : null,
    pressureKpa: presIdx >= 0 ? toNum(c[presIdx]) : null,
  }));
  applyPressureNorm(rows, warnings);
  warnings.push('已按数值范围智能推测列含义，建议切换到「原始前 10 行」核对');
  return { format: 'heuristic', guessed: true, headers: firstIsHeader ? firstCells : [], rows, rawPreviewLines, warnings };
}

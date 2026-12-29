/**
 * 功能：定义历史采样、TF 写入门禁与浏览器端 CSV 解析结果类型。
 */
export interface HistorySamplePoint {
  time: string;
  indoorC: number | null;
  indoorHum: number | null;
  outdoorC: number | null;
  outdoorHum: number | null;
  pressureKpa: number | null;
}

export interface HistoryStatus {
  writeEnabled: boolean;
  intervalSec: number;
  probeOk: boolean;
  probeEpoch: number;
  probeMsg: string;
  writeFaulted: boolean;
  lastWriteError: string;
  lastWriteEpoch: number;
  ramCount: number;
  tfMounted: boolean;
  tfReadOnly: boolean;
  currentLogPath: string;
  currentLogBytes: number;
  maxFileBytes: number;
}

export type CsvFormatKind =
  | 'v2'
  | 'legacy_t'
  | 'legacy_w'
  | 'header_matched'
  | 'heuristic'
  | 'unrecognized';

export interface ParsedHistoryCsv {
  format: CsvFormatKind;
  guessed: boolean;
  headers: string[];
  rows: HistorySamplePoint[];
  rawPreviewLines: string[];
  warnings: string[];
}

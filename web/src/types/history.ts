/** time 为 Unix 毫秒；同秒可能采样多次，表格按来源、日期和记录位置区分。 */
export interface HistorySamplePoint {
  time: number;
  key: string;
  indoorC: number | null;
  indoorHum: number | null;
  outdoorC: number | null;
  outdoorHum: number | null;
  pressureKpa: number | null;
}

export interface RangeStatus {
  writeEnabled: boolean;
  intervalSec: number;
  writeFaulted: boolean;
  lastWriteError: string;
  tfMounted: boolean;
}

export interface HistoryStatus extends RangeStatus {
  probeOk: boolean;
  probeEpoch: number;
  probeMsg: string;
  lastWriteEpoch: number;
  ramCount: number;
  tfReadOnly: boolean;
}

export interface HistorySnapshot {
  version: string;
  status: RangeStatus;
  rows: HistorySamplePoint[];
}

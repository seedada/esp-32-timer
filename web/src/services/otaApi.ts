/**
 * 功能：封装 /api/ota/* 接口与 ?preview=1 模拟状态；上传走 XMLHttpRequest 以提供真实进度条。
 */
import { isPreviewQueryEnabled } from './deviceApi';

export interface OtaStatus {
  firmwareVersion: string;
  runningPartition: string;
  targetPartition: string;
  targetSlotBytes: number;
  canRollBack: boolean;
  rollbackVersion: string;
  pendingVerify: boolean;
  confirmRemainingSec: number;
  busy: boolean;
  rebooting: boolean;
  writtenBytes: number;
  expectedBytes: number;
  lastError: string;
}

let mockOta: OtaStatus = {
  firmwareVersion: __FIRMWARE_VERSION__,
  runningPartition: 'app0',
  targetPartition: 'app1',
  targetSlotBytes: 4194304,
  canRollBack: true,
  rollbackVersion: '2.0.0-beta.3',
  pendingVerify: false,
  confirmRemainingSec: 0,
  busy: false,
  rebooting: false,
  writtenBytes: 0,
  expectedBytes: 0,
  lastError: '',
};

async function readErr(res: Response, fallback: string): Promise<Error> {
  try {
    const j = (await res.json()) as { error?: string };
    if (j.error) return new Error(j.error);
  } catch {
    // 忽略非 JSON 错误体
  }
  return new Error(`${fallback}（HTTP ${res.status}）`);
}

export async function loadOtaStatus(forceMock = false): Promise<OtaStatus> {
  if (forceMock || isPreviewQueryEnabled()) return { ...mockOta };
  const res = await fetch('/api/ota/status', { headers: { Accept: 'application/json' } });
  if (!res.ok) throw await readErr(res, '无法读取升级状态');
  return (await res.json()) as OtaStatus;
}

export async function confirmOtaApp(forceMock = false): Promise<OtaStatus> {
  if (forceMock || isPreviewQueryEnabled()) {
    mockOta = { ...mockOta, pendingVerify: false, confirmRemainingSec: 0 };
    return { ...mockOta };
  }
  const res = await fetch('/api/ota/confirm', { method: 'POST', headers: { Accept: 'application/json' } });
  if (!res.ok) throw await readErr(res, '确认新固件失败');
  return (await res.json()) as OtaStatus;
}

export async function rollbackOtaApp(forceMock = false): Promise<OtaStatus> {
  if (forceMock || isPreviewQueryEnabled()) {
    mockOta = { ...mockOta, rebooting: true };
    return { ...mockOta };
  }
  const res = await fetch('/api/ota/rollback', { method: 'POST', headers: { Accept: 'application/json' } });
  if (!res.ok) throw await readErr(res, '回滚失败');
  return (await res.json()) as OtaStatus;
}

// 设备写入 Flash 时不能让后台轮询排队；例如轮询前检查 otaUploading。
export let otaUploading = false;

export function uploadOtaFirmware(
  file: File,
  md5Hex: string,
  onProgress: (pct: number) => void,
  forceMock = false,
): Promise<{ ok: boolean; rebooting?: boolean; targetPartition?: string }> {
  if (forceMock || isPreviewQueryEnabled()) {
    return new Promise((resolve) => {
      onProgress(35);
      window.setTimeout(() => onProgress(80), 180);
      window.setTimeout(() => {
        onProgress(100);
        resolve({ ok: true, rebooting: true, targetPartition: mockOta.targetPartition });
      }, 360);
    });
  }

  return new Promise((resolve, reject) => {
    const xhr = new XMLHttpRequest();
    const url = `/api/ota/upload?size=${encodeURIComponent(String(file.size))}&md5=${encodeURIComponent(md5Hex)}`;
    xhr.open('POST', url, true);
    xhr.upload.onprogress = (ev) => {
      if (ev.lengthComputable && ev.total > 0) {
        onProgress(Math.min(99, Math.round((ev.loaded / ev.total) * 100)));
      }
    };
    xhr.onload = () => {
      try {
        const json = JSON.parse(xhr.responseText || '{}') as { ok?: boolean; error?: string; rebooting?: boolean; targetPartition?: string };
        if (xhr.status >= 200 && xhr.status < 300 && json.ok) {
          onProgress(100);
          resolve({ ok: true, rebooting: json.rebooting, targetPartition: json.targetPartition });
        } else {
          reject(new Error(json.error || `升级失败（HTTP ${xhr.status}）`));
        }
      } catch {
        reject(new Error(`升级失败（HTTP ${xhr.status}）`));
      }
    };
    xhr.onerror = () => reject(new Error('网络中断，已中止上传'));
    const form = new FormData();
    form.append('firmware', file, file.name);
    xhr.onloadstart = () => { otaUploading = true; };
    xhr.onloadend = () => { otaUploading = false; };
    xhr.send(form);
  });
}

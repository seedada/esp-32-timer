import { deviceRequest } from './deviceRequest.ts';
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
  const res = await deviceRequest('/api/ota/status', { headers: { Accept: 'application/json' } });
  if (!res.ok) throw await readErr(res, '无法读取升级状态');
  return (await res.json()) as OtaStatus;
}

export async function confirmOtaApp(forceMock = false): Promise<OtaStatus> {
  if (forceMock || isPreviewQueryEnabled()) {
    mockOta = { ...mockOta, pendingVerify: false, confirmRemainingSec: 0 };
    return { ...mockOta };
  }
  const res = await deviceRequest('/api/ota/confirm', { method: 'POST', headers: { Accept: 'application/json' } });
  if (!res.ok) throw await readErr(res, '确认新固件失败');
  return (await res.json()) as OtaStatus;
}

export async function rollbackOtaApp(forceMock = false): Promise<OtaStatus> {
  if (forceMock || isPreviewQueryEnabled()) {
    mockOta = { ...mockOta, rebooting: true };
    return { ...mockOta };
  }
  const res = await deviceRequest('/api/ota/rollback', { method: 'POST', headers: { Accept: 'application/json' } });
  if (!res.ok) throw await readErr(res, '回滚失败');
  return (await res.json()) as OtaStatus;
}

// 设备写入 Flash 时不能让后台轮询排队；例如轮询前检查 otaUploading。
export let otaUploading = false;

const chunkSize = 16384;
const wait = (ms: number) => new Promise<void>(resolve => setTimeout(resolve, ms));

/** path 如 resume?session=abc；仅 chunk 带 body。无回执时返回空值，由调用方按阶段决定能否重试。 */
async function otaPost(path: string, body?: FormData, lastStartAttempt = false, timeout = 12000) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), timeout);
  try {
    const res = await fetch(`/api/ota/${path}`, { method: 'POST', body, signal: controller.signal }).catch(() => null);
    // start 最后一次仍忙时保留设备给出的具体原因，不能声称已有断点。
    if (!res || (!lastStartAttempt && [408, 429, 502, 503, 504].includes(res.status))) return;
    if (!res.ok) throw await readErr(res, '升级失败');
    const reply = await res.json().catch(() => null);
    if (reply?.ok === false) throw new Error(reply.error || '升级失败');
    if (reply?.ok === true) return reply;
  } finally {
    clearTimeout(timer);
  }
}

/**
 * 例：uploadOtaFirmware(file, md5Hex, (bytes, retry) => …, isMock)。
 * bytes 仅计设备已确认的字节；retry 是本片连续重试次数，预览不访问设备。
 */
export async function uploadOtaFirmware(
  file: File,
  md5Hex: string,
  onProgress: (bytes: number, retry: number) => void,
  forceMock = false,
): Promise<{ ok: boolean; rebooting: boolean; targetPartition: string }> {
  if (otaUploading) throw new Error('正在上传固件');
  otaUploading = true;
  try {
    const { size } = file;
    if (forceMock || isPreviewQueryEnabled()) {
      for (const fraction of [0, 0.5, 1]) {
        onProgress(Math.floor(size * fraction), 0);
        if (fraction < 1) await wait(180);
      }
      return { ok: true, rebooting: true, targetPartition: mockOta.targetPartition };
    }

    let offset = 0;
    let session = '';
    let retry = 0;
    let adaptive = false;
    let block = chunkSize;
    while (offset < size) {
      const started = performance.now();
      const end = Math.min(offset + block, size);
      let reply;
      if (!session) {
        reply = await otaPost(`start?size=${size}&md5=${md5Hex}`, undefined, retry === 5);
        if (!reply && retry === 5) throw new Error('未收到设备确认，请检查连接后重选同一固件');
      } else {
        const body = new FormData();
        body.append('firmware', file.slice(offset, end), 'firmware.bin');
        // 为 multipart 边界、排队和 Flash 回执留出余量，浏览器不能先于设备放弃。
        const timeout = adaptive ? Math.min(30000, 18000 + Math.ceil(block / 1024) * 1000 + retry * 1500) : 12000;
        reply = await otaPost(`chunk?session=${session}&offset=${offset}`, body, false, timeout);
      }
      // 写入后掉线也会丢回执。仅查询原会话，不能在设备重启后悄悄开启新会话。
      const uncertain = !reply;
      while (!reply) {
        if (retry === 5) throw new Error('连接中断，请在 180 秒内重选同一固件尝试续传');
        onProgress(offset, ++retry);
        await wait(250 * 2 ** (retry - 1));
        if (!session) break;
        // 连续离线时只查原会话，不耗尽数据重发次数。留出 30 秒处理最后的应答。
        do {
          reply = await otaPost(`resume?session=${session}`);
          if (reply || !adaptive) break;
          if (performance.now() - started >= 150000) throw new Error('连接未恢复，请重选同一固件');
          await wait(3000);
        } while (!reply);
      }
      if (!reply) continue;
      const { writtenBytes, session: id } = reply;
      if (typeof id !== 'string' || !id || (session && encodeURIComponent(id) !== session)) {
        throw new Error('升级会话无效');
      }
      if (!session) adaptive = reply.adaptive === true;
      if (session && uncertain && writtenBytes === offset) {
        if (adaptive) block = Math.max(512, block / 2);
        continue;
      }
      if (session ? writtenBytes !== end : !Number.isInteger(writtenBytes) || writtenBytes < 0 ||
          writtenBytes > size || (writtenBytes !== size && writtenBytes % (adaptive ? 512 : chunkSize) !== 0)) {
        throw new Error('固件偏移无效');
      }
      // 先发最小片探速；快慢阈值分开，避免正常波动导致每片都换档。
      if (adaptive) {
        const ms = performance.now() - started;
        if (!session) block = 512;
        else if (uncertain || ms > 3500) block = Math.max(512, block / 2);
        else if (ms < 1100) block = Math.min(chunkSize, block * 2);
      }
      session = encodeURIComponent(id);
      offset = writtenBytes;
      retry = 0;
      onProgress(offset, 0);
    }
    const result = await otaPost(`finish?session=${session}`);
    if (result?.rebooting !== true || typeof result.targetPartition !== 'string' || !result.targetPartition) {
      throw new Error('升级结果未知，请检查设备版本和试运行状态');
    }
    return result;
  } finally {
    otaUploading = false;
  }
}

<script setup lang="ts">
/**
 * 功能：单文件 firmware.bin 流式升级与双槽位一键回滚卡片（置于「设备」页内）。
 * 约束：纯留白分层，无装饰性横线；上传前本地预校验头部与 MD5。
 */
import { ref } from 'vue';
import type { OtaStatus } from '../../services/otaApi';
import { uploadOtaFirmware } from '../../services/otaApi';
import { computeBufferMd5Hex } from '../../utils/md5';

const props = defineProps<{
  status: OtaStatus | null;
  isMock: boolean;
}>();

const emit = defineEmits<{
  refresh: [];
  confirm: [];
  rollback: [];
}>();

const picker = ref<HTMLInputElement | null>(null);
const selectedFile = ref<File | null>(null);
const localMd5 = ref('');
const uploading = ref(false);
const progressPct = ref(0);
const speed = ref('');
const msg = ref('');
const msgErr = ref(false);

function setMsg(text: string, err = false) {
  msg.value = text;
  msgErr.value = err;
}

function formatSize(bytes: number): string {
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

async function onFilePick(event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0] ?? null;
  selectedFile.value = null;
  localMd5.value = '';
  progressPct.value = 0;
  setMsg('');
  if (!file) return;

  if (!file.name.toLowerCase().endsWith('.bin')) {
    setMsg('请选择本工程生成的 .bin 固件文件', true);
    input.value = '';
    return;
  }
  const slotMax = props.status?.targetSlotBytes ?? 4194304;
  if (file.size < 65536 || file.size > slotMax) {
    setMsg(`文件大小无效（需在 64 KB 到 ${formatSize(slotMax)} 之间）`, true);
    input.value = '';
    return;
  }

  try {
    setMsg('正在校验镜像头并计算 MD5…');
    const buf = await file.arrayBuffer();
    const head = new Uint8Array(buf, 0, Math.min(24, buf.byteLength));
    const chipId = head[12] | (head[13] << 8);
    if (head.length < 24 || head[0] !== 0xe9 || head[1] === 0 || head[1] > 16 || chipId !== 0) {
      setMsg('文件不是有效的原始 ESP32 应用镜像', true);
      input.value = '';
      return;
    }
    localMd5.value = computeBufferMd5Hex(buf);
    selectedFile.value = file;
    setMsg(`预检通过，MD5：${localMd5.value.slice(0, 12)}…`);
  } catch {
    setMsg('读取本地文件失败', true);
  }
}

async function handleUpload() {
  const file = selectedFile.value;
  if (!file || !localMd5.value || uploading.value) return;
  const target = props.status?.targetPartition ?? '备用分区';
  const ok = window.confirm(
    `确认将 ${file.name}（${formatSize(file.size)}）写入 ${target} 并重启？\n升级期间请保持供电，不要刷新页面。`,
  );
  if (!ok) return;

  uploading.value = true;
  progressPct.value = 0;
  setMsg('正在上传并写入备用分区，请勿断电…');
  try {
    // 首个成功回执可能包含上次写入的数据，不能把它算进本次平均速度。
    let base: number | undefined;
    let started = 0;
    speed.value = '';
    await uploadOtaFirmware(file, localMd5.value, (bytes, retry) => {
      progressPct.value = Math.floor(bytes * 100 / file.size);
      if (retry) {
        setMsg(`连接中断，正在重试 ${retry}/5，请勿断电…`);
        return;
      }
      if (base === undefined) {
        base = bytes;
        started = performance.now();
      } else {
        speed.value = `${((bytes - base) / 1024 * 1000 / Math.max(1, performance.now() - started)).toFixed(1)} KiB/s`;
      }
      setMsg(bytes === file.size ? '接收完成，正在校验…' : '正在写入备用分区，请勿断电…');
    }, props.isMock);
    setMsg(
      props.isMock
        ? '模拟升级完成（真实设备会自动重启并进入 15 秒试运行）'
        : '升级成功，设备约 1.5 秒后重启；请稍候 8 秒自动重连…',
    );
    if (!props.isMock) {
      window.setTimeout(() => window.location.reload(), 9000);
    }
  } catch (err) {
    setMsg(err instanceof Error ? err.message : '升级失败', true);
    emit('refresh');
  } finally {
    // 同一文件再次选择也要触发 change，重新计算 MD5 后再请求恢复。
    if (picker.value) picker.value.value = '';
    selectedFile.value = null;
    uploading.value = false;
  }
}

function handleRollbackClick() {
  if (!props.status?.canRollBack) return;
  const ver = props.status.rollbackVersion || '上一版本';
  const ok = window.confirm(`确认切换回备用槽位 ${props.status.targetPartition}（${ver}）并重启设备？`);
  if (ok) emit('rollback');
}
</script>

<template>
  <article class="card ota-card">
    <div class="card-head">
      <div>
        <h2 class="card-title">固件升级与回滚（OTA）</h2>
        <p class="muted">直接上传单个 firmware.bin 写入备用槽位，不改分区表与配置</p>
      </div>
      <span v-if="status" :class="['badge', status.pendingVerify ? 'warn' : 'ok']">
        {{ status.pendingVerify ? `试运行 ${status.confirmRemainingSec}s` : `当前 ${status.runningPartition}` }}
      </span>
    </div>

    <div v-if="status" class="metrics">
      <div class="metric">
        <span class="metric-label">当前 → 目标槽位</span>
        <span class="metric-value">{{ status.runningPartition }} → {{ status.targetPartition }}</span>
      </div>
      <div class="metric">
        <span class="metric-label">备用槽位版本</span>
        <span class="metric-value">
          {{ status.canRollBack ? (status.rollbackVersion || '可回滚') : '暂无旧固件' }}
        </span>
      </div>
    </div>

    <label class="file-picker">
      <span class="field-label">选择 firmware.bin（最大 {{ formatSize(status?.targetSlotBytes ?? 4194304) }}）</span>
      <input type="file" accept=".bin" :disabled="uploading" @change="onFilePick" ref="picker" />
    </label>

    <div v-if="uploading || progressPct > 0" class="prog-wrap">
      <div class="prog-track">
        <div class="prog-fill" :style="{ width: `${progressPct}%` }" />
      </div>
      <span class="muted">已确认 {{ progressPct }}% {{ speed }}</span>
    </div>

    <p v-if="msg" :class="['ota-msg', { err: msgErr }]">{{ msg }}</p>
    <p v-else-if="status?.lastError" class="ota-msg err">上次提示：{{ status.lastError }}</p>

    <div class="btn-row">
      <button
        type="button"
        class="primary-btn"
        :disabled="uploading || !selectedFile"
        @click="handleUpload"
      >
        {{ uploading ? '写入中…' : '上传并升级' }}
      </button>
      <button
        v-if="status?.pendingVerify"
        type="button"
        class="soft-btn"
        :disabled="uploading"
        @click="emit('confirm')"
      >
        立即确认保留
      </button>
      <button
        v-if="status?.canRollBack"
        type="button"
        class="soft-btn"
        :disabled="uploading"
        @click="handleRollbackClick"
      >
        回滚上一版本
      </button>
    </div>
  </article>
</template>

<style scoped>
.ota-card {
  gap: 12px;
}

.file-picker {
  background: var(--bg-canvas);
  border-radius: var(--radius-md);
  padding: 12px;
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.field-label {
  font-size: 12px;
  font-weight: 600;
  color: var(--text-secondary);
}

.prog-wrap {
  display: flex;
  align-items: center;
  gap: 10px;
}

.prog-track {
  flex: 1;
  height: 8px;
  border-radius: 999px;
  background: var(--bg-canvas);
  overflow: hidden;
}

.prog-fill {
  height: 100%;
  border-radius: 999px;
  background: var(--accent);
  transition: width 0.18s ease;
}

.ota-msg {
  margin: 0;
  font-size: 12px;
  color: var(--ok-text);
  word-break: break-word;
}

.ota-msg.err {
  color: var(--warn-text);
}

.btn-row {
  display: flex;
  flex-wrap: wrap;
  gap: 10px;
}
</style>

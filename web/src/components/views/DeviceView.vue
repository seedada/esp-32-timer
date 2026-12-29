<script setup lang="ts">
/**
 * 功能：设备诊断页，展示设备上报的硬件参数（含 TF 只读状态与 CSD 摘要）。
 * 参数：info 来自 GET /api/system/info 的硬件状态对象。
 */
import type { OtaStatus } from '../../services/otaApi';
import type { SystemInfo } from '../../types/device';
import { formatUptimeClock } from '../../utils/appearance';
import OtaCard from '../device/OtaCard.vue';

import { ref, watch, onUnmounted } from 'vue';
import { loadHistoryStatus, runHistoryProbe, updateHistoryConfig } from '../../services/historyApi';
import type { HistoryStatus } from '../../types/history';

const props = defineProps<{
  info: SystemInfo | null;
  otaStatus: OtaStatus | null;
  isMock: boolean;
  offline?: boolean;
}>();

const emit = defineEmits<{
  'refresh-ota': [];
  'confirm-ota': [];
  'rollback-ota': [];
}>();

const history = ref<HistoryStatus>();
const saving = ref(false), message = ref(''), stale = ref(false);
let revision = 0, disposed = false, refreshPending = false;
let expected: boolean | number | undefined;
/** 不传参数仅读取；如 record(600) 仅调整间隔。只有用户明确开启长期保存才允许写测试文件。 */
async function record(option?: boolean | number) {
  if (saving.value || !props.info || props.offline || disposed || (stale.value && option !== undefined)) return;
  const current = revision, mock = props.isMock;
  refreshPending = false;
  saving.value = true;
  message.value = '';
  try {
    if (option === true) {
      const probe = await runHistoryProbe(mock);
      if (current !== revision) return;
      history.value = probe;
      if (!probe.probeOk || probe.writeFaulted) throw Error(probe.probeMsg);
    }
    const status = option === undefined ? await loadHistoryStatus(mock) :
      await updateHistoryConfig(typeof option === 'number' ? {intervalSec:option} : {writeEnabled:option}, mock);
    if (refreshPending || current !== revision) return;
    history.value = status;
    stale.value = false;
    if (expected !== undefined && expected !== (typeof expected === 'number' ? status.intervalSec : status.writeEnabled)) {
      message.value = '设置未生效';
    }
    expected = undefined;
  } catch (e) {
    if (current !== revision) return;
    // POST 可能已落盘，丢失响应时只核实目标值；自检也不能自动重做。
    if (option !== undefined && e instanceof TypeError) {
      expected = option;
      refreshPending = true;
    } else {
      stale.value = option === undefined;
      if (e instanceof Error && !(e instanceof TypeError)) message.value = e.message;
    }
  } finally {
    saving.value = false;
    // 保存期间可能收到多次轮询，等写请求结束再读一次，避免旧响应覆盖新状态。
    if (refreshPending) void record();
  }
}
// 系统轮询每次都会替换对象，只在卡状态或数据来源变化时读取完整错误和采样间隔。
watch([
  () => props.isMock, () => props.info?.tfCard.mounted, () => props.info?.tfCard.writeEnabled,
  () => props.info?.tfCard.writeFaulted, () => props.info?.tfCard.readOnly, () => props.info?.tfCard.lastProbeOk,
  () => props.offline,
], ([mock, mounted, , fault], previous) => {
  // 自检本身会改变探测结果；只有切换来源、离线、掉卡或新增故障才中止后续写入。
  const changed = mock !== previous[0] || !mounted;
  if (changed) {
    expected = undefined;
    history.value = undefined;
  }
  if (changed || props.offline || (fault && !previous[3])) revision++;
  refreshPending = true;
  message.value = '';
  stale.value = !!props.offline || !!history.value;
  void record();
}, { immediate: true });
// 只有状态失效才借下一次系统轮询重读，不另设定时器。
watch(() => props.info, () => { if (stale.value) void record(); });
onUnmounted(() => { disposed = true; revision++; });

function formatKb(bytes: number): string {
  return `${Math.round(bytes / 1024)} KB`;
}

function formatMb(bytes: number): string {
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

const dhtLabels = {
  pending: '等待采样', ok: '采样正常', timeout: '响应超时', checksum: '校验失败',
  invalid: '读数异常', inactive: '使用 BME280，未启用单总线',
};
</script>

<template>
  <section v-if="info" class="device-grid">
    <article class="card">
      <div class="card-head">
        <h2 class="card-title">系统与内存</h2>
        <span class="badge">{{ info.firmwareVersion }}</span>
      </div>
      <div class="metrics">
        <div class="metric">
          <span class="metric-label">主控芯片</span>
          <span class="metric-value">{{ info.chipModel }}</span>
        </div>
        <div class="metric">
          <span class="metric-label">可用堆内存</span>
          <span class="metric-value">
            {{ formatKb(info.freeHeapBytes) }}
            <template v-if="info.freeMaxAllocBytes !== undefined">
              （最大块 {{ formatKb(info.freeMaxAllocBytes) }}）
            </template>
          </span>
        </div>
        <div class="metric">
          <span class="metric-label">局域网地址</span>
          <span class="metric-value">{{ info.ipAddress }}</span>
        </div>
        <div class="metric">
          <span class="metric-label">运行时间</span>
          <span class="metric-value">{{ formatUptimeClock(info.uptimeSeconds) }}</span>
        </div>
      </div>
      <p class="muted">存储方案：{{ formatMb(info.storage.flashBytes) }} · {{ info.storage.plan }}</p>
    </article>

    <article class="card">
      <div class="card-head">
        <h2 class="card-title">屏幕与背光</h2>
        <span :class="['badge', info.display.ready ? 'ok' : 'warn']">
          {{ info.display.ready ? '已就绪' : '未就绪' }}
        </span>
      </div>
      <div class="metrics">
        <div class="metric">
          <span class="metric-label">分辨率</span>
          <span class="metric-value">{{ info.display.width }} × {{ info.display.height }}</span>
        </div>
        <div class="metric">
          <span class="metric-label">当前背光</span>
          <span class="metric-value">{{ info.display.backlightDuty }} / {{ info.display.backlightMaxDuty }}</span>
        </div>
      </div>
      <p class="muted">{{ info.display.driver }}（旋转 {{ info.display.rotation }}）</p>
    </article>

    <article class="card">
      <div class="card-head">
        <h2 class="card-title">记录设置 · TF 卡</h2>
        <span v-if="stale" class="badge warn">状态未更新</span>
        <span v-else-if="history" class="badge">{{ !history.tfMounted ? '未挂载' : history.writeFaulted ? '故障锁定只读' : history.writeEnabled ? '长期保存已开启' : '只读' }}</span>
      </div>
      <div v-if="history && !stale" class="card-head">
        <label>采样间隔 <select class="soft-btn" :disabled="saving" :value="history.intervalSec" @change="record(Number(($event.target as HTMLSelectElement).value))">
          <option v-for="n in [...new Set([60,300,600,1800,3600,history.intervalSec])]" :key="n" :value="n">{{ n/60 }} 分钟</option>
        </select></label>
        <button class="soft-btn" :disabled="saving || !history.tfMounted" @click="record(!history.writeEnabled)">{{ history.writeEnabled?'停止长期保存':'自检并开启长期保存' }}</button>
      </div>
      <p v-if="history?.lastWriteError || message || (stale && !offline && !saving)" class="error-box">
        {{ history?.lastWriteError || message || '暂未读到记录设置，将自动重试' }}
        <button v-if="!offline" class="soft-btn" @click="record()" :disabled="saving">刷新</button>
      </p>
      <div class="metrics">
        <div class="metric">
          <span class="metric-label">容量 / 文件数</span>
          <span class="metric-value">
            {{ info.tfCard.capacityMb ? `${info.tfCard.capacityMb} MB` : '--' }}
            <template v-if="info.tfCard.rootFileCount !== undefined"> · {{ info.tfCard.rootFileCount }} 项</template>
          </span>
        </div>
        <div class="metric">
          <span class="metric-label">扇区 0 / CMD59</span>
          <span class="metric-value">
            {{ info.tfCard.sector0SigHex || '--' }} / {{ info.tfCard.cmd59R1Hex || '--' }}
          </span>
        </div>
      </div>
      <p v-if="info.tfCard.csdHex" class="mono-pill">CSD: {{ info.tfCard.csdHex }}</p>
      <p class="muted">
        {{ info.tfCard.error }}
        <template v-if="info.tfCard.rootFilesSample"> · 示例：{{ info.tfCard.rootFilesSample }}</template>
      </p>
    </article>

    <article class="card">
      <div class="card-head">
        <h2 class="card-title">环境传感器</h2>
        <span :class="['badge', info.sensor.detected ? 'ok' : 'warn']">
          {{ info.sensor.detected ? info.sensor.model : '未检测到' }}
        </span>
      </div>
      <div class="metrics">
        <div class="metric">
          <span class="metric-label">室内温度</span>
          <span class="metric-value">
            {{ info.sensor.temperatureC !== null ? `${info.sensor.temperatureC.toFixed(1)} °C` : '--' }}
          </span>
        </div>
        <div v-if="info.sensor.humidityPct != null" class="metric">
          <span class="metric-label">室内湿度</span>
          <span class="metric-value">{{ Math.round(info.sensor.humidityPct) }}%</span>
        </div>
        <div v-if="info.sensor.pressureKpa !== null" class="metric">
          <span class="metric-label">室内气压</span>
          <span class="metric-value">
            {{ info.sensor.pressureKpa !== null ? `${info.sensor.pressureKpa.toFixed(2)} kPa` : '--' }}
          </span>
        </div>
      </div>
      <p class="muted">
        I²C 扫描地址：{{ info.sensor.scannedAddresses.length ? info.sensor.scannedAddresses.join(', ') : '无响应' }}
      </p>
      <p v-if="info.sensor.dhtStatus" class="muted">
        GPIO{{ info.sensor.dhtPin }} · DHT{{ info.sensor.dhtType || '' }}：{{ dhtLabels[info.sensor.dhtStatus] }}
        <span v-if="info.sensor.model === 'BMP280' && info.sensor.temperatureC !== null"> · 当前使用 BMP280 温度</span>
      </p>
    </article>
  </section>
  <article v-else class="card">
    <p class="muted">暂未获取到设备诊断数据。</p>
  </article>

  <section class="ota-section">
    <OtaCard
      :status="otaStatus"
      :is-mock="isMock"
      @refresh="emit('refresh-ota')"
      @confirm="emit('confirm-ota')"
      @rollback="emit('rollback-ota')"
    />
  </section>
</template>

<style scoped>
.device-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(min(100%, 390px), 1fr));
  gap: 16px;
}

.mono-pill {
  margin: 0;
  padding: 8px 10px;
  border-radius: 10px;
  background: var(--bg-canvas);
  color: var(--text-secondary);
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12px;
  word-break: break-all;
}
</style>

<script setup lang="ts">
/**
 * 功能：设备诊断页，展示设备上报的硬件参数（含 TF 只读状态与 CSD 摘要）。
 * 参数：info 来自 GET /api/system/info 的硬件状态对象。
 */
import type { OtaStatus } from '../../services/otaApi';
import type { AlarmConfig, AlarmRuntime, BuzzerPattern } from '../../types/alarm';
import type { SystemInfo } from '../../types/device';
import { formatUptimeClock } from '../../utils/appearance';
import AlarmBuzzerCard from '../device/AlarmBuzzerCard.vue';
import OtaCard from '../device/OtaCard.vue';

defineProps<{
  info: SystemInfo | null;
  otaStatus: OtaStatus | null;
  alarmConfig: AlarmConfig | null;
  alarmRuntime: AlarmRuntime | null;
  alarmBusy: boolean;
  alarmFeedback: string;
  alarmFeedbackError: boolean;
  isMock: boolean;
}>();

const emit = defineEmits<{
  'refresh-ota': [];
  'confirm-ota': [];
  'rollback-ota': [];
  'save-alarm': [cfg: AlarmConfig];
  'test-beep': [pattern: BuzzerPattern];
  'stop-beep': [];
}>();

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
        <h2 class="card-title">TF 卡软件 SPI</h2>
        <span :class="['badge', info.tfCard.mounted ? (info.tfCard.writeFaulted ? 'warn' : 'ok') : 'warn']">
          {{
            !info.tfCard.mounted
              ? '未挂载'
              : info.tfCard.writeFaulted
                ? '故障锁定只读'
                : info.tfCard.writeEnabled
                  ? '受控写入已开'
                  : info.tfCard.lastProbeOk
                    ? '已自检 · 只读'
                    : '只读已挂载'
          }}
        </span>
      </div>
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
    <AlarmBuzzerCard
      :config="alarmConfig"
      :runtime="alarmRuntime"
      :busy="alarmBusy"
      :feedback-text="alarmFeedback"
      :feedback-error="alarmFeedbackError"
      @save="emit('save-alarm', $event)"
      @test-beep="emit('test-beep', $event)"
      @stop-beep="emit('stop-beep')"
    />
  </section>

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
  grid-template-columns: repeat(auto-fit, minmax(300px, 1fr));
  gap: 18px;
}

.ota-section {
  margin-top: 20px;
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

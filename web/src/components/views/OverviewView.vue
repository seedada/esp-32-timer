<script setup lang="ts">
/**
 * 功能：总览页，置顶展示 480x320 实时预览框、快捷外观切换、室内 BMP280 实测与天气接入状态。
 * 参数：previewData 实时画面数据、systemInfo 设备状态、config 当前外观设置、appliedBrightness 当前亮度。
 */
import type { SystemInfo } from '../../types/device';
import type { AppearanceMode, ClockPreviewData, ThemeKind, UiConfig, UiRuntimeState } from '../../types/ui';
import { brightnessToPercent, formatUptimeClock } from '../../utils/appearance';
import ClockScreenPreview from '../preview/ClockScreenPreview.vue';

defineProps<{
  previewData: ClockPreviewData;
  systemInfo: SystemInfo | null;
  config: UiConfig;
  runtime: UiRuntimeState | null;
  appliedBrightness: number;
  busy: boolean;
}>();

const emit = defineEmits<{
  'quick-mode': [mode: AppearanceMode];
  'preview-device': [theme: ThemeKind | null];
  'goto-appearance': [];
}>();

const MODES: Array<{ id: AppearanceMode; label: string }> = [
  { id: 'auto', label: '自动定时' },
  { id: 'light', label: '固定浅色' },
  { id: 'dark', label: '固定深色' },
];
</script>

<template>
  <div class="two-col">
    <section class="preview-col">
      <div class="card preview-card">
        <div class="card-head">
          <div>
            <h2 class="card-title">时钟屏幕实时预览</h2>
            <p class="muted">
              480 × 320 横屏 · 当前{{ previewData.theme === 'light' ? '浅色' : '深色' }}外观 · 亮度 {{ brightnessToPercent(appliedBrightness) }}%
            </p>
          </div>
          <span v-if="runtime?.previewActive" class="badge warn">
            真机预览 {{ runtime.previewRemainingSeconds }}s
          </span>
        </div>

        <ClockScreenPreview
          :data="previewData"
          :brightness-percent="brightnessToPercent(appliedBrightness)"
        />

        <div class="quick-bar">
          <div class="segmented" role="group" aria-label="快捷外观模式">
            <button
              v-for="item in MODES"
              :key="item.id"
              type="button"
              :disabled="busy"
              :class="['seg-btn', { active: config.appearanceMode === item.id }]"
              @click="emit('quick-mode', item.id)"
            >
              {{ item.label }}
            </button>
          </div>
          <button
            type="button"
            class="soft-btn"
            :disabled="busy"
            @click="emit('preview-device', previewData.theme === 'light' ? 'dark' : 'light')"
          >
            真机试看{{ previewData.theme === 'light' ? '深色' : '浅色' }}
          </button>
        </div>
      </div>
    </section>

    <section class="info-col">
      <article class="card">
        <div class="card-head">
          <h2 class="card-title">室内环境{{ previewData.sensorModel ? ` · ${previewData.sensorModel}` : '' }}</h2>
          <span :class="['badge', previewData.sensorValid ? 'ok' : 'warn']">
            {{ previewData.sensorValid ? (systemInfo?.sensor.dhtStatus === 'ok' ? `GPIO${systemInfo.sensor.dhtPin}` : `I²C ${systemInfo?.sensor.i2cAddressHex}`) : previewData.sensorModel ? '暂无读数' : '未检测到' }}
          </span>
        </div>
        <div class="metrics">
          <div class="metric">
            <span class="metric-label">室内温度</span>
            <span class="metric-value big">
              {{ previewData.sensorValid && previewData.indoorTempC !== null ? `${previewData.indoorTempC.toFixed(1)} °C` : '--' }}
            </span>
          </div>
          <div v-if="previewData.indoorHumidityPct !== null" class="metric">
            <span class="metric-label">室内湿度</span>
            <span class="metric-value big">{{ previewData.indoorHumidityPct }}%</span>
          </div>
          <div v-if="previewData.indoorPressureKpa !== null" class="metric">
            <span class="metric-label">室内气压</span>
            <span class="metric-value big">{{ previewData.indoorPressureKpa.toFixed(2) }} kPa</span>
          </div>
        </div>
      </article>

      <article class="card">
        <div class="card-head">
          <h2 class="card-title">天气与校时状态</h2>
          <span
            :class="[
              'badge',
              previewData.weatherError
                ? 'warn'
                : previewData.weatherValid
                  ? 'ok'
                  : 'neutral',
            ]"
          >
            {{
              previewData.weatherLoading
                ? '同步中'
                : previewData.weatherError
                  ? '待重试'
                  : previewData.weatherValid
                    ? (previewData.weatherProviderLabel ? '已同步' : '模拟场景')
                    : '待获取'
            }}
          </span>
        </div>
        <div class="metrics">
          <div class="metric">
            <span class="metric-label">天气源</span>
            <span class="metric-value">
              {{ previewData.weatherProviderLabel || (previewData.weatherValid ? '模拟天气' : '尚未配置') }}
            </span>
          </div>
          <div class="metric">
            <span class="metric-label">运行时间</span>
            <span class="metric-value">{{ formatUptimeClock(previewData.uptimeSeconds) }}</span>
          </div>
        </div>
        <div class="card-foot">
          <span class="muted">{{ previewData.weatherError || '可前往「外观」细调定时切换时刻与夜间亮度。' }}</span>
          <button type="button" class="link-btn" @click="emit('goto-appearance')">外观设置</button>
        </div>
      </article>
    </section>
  </div>
</template>

<style scoped>
.two-col {
  display: grid;
  grid-template-columns: minmax(0, 1.35fr) minmax(0, 1fr);
  gap: 18px;
  align-items: start;
}

.preview-col,
.info-col {
  display: flex;
  flex-direction: column;
  gap: 18px;
}

.quick-bar {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}

.segmented {
  display: inline-flex;
  padding: 4px;
  border-radius: 999px;
  background: var(--bg-canvas);
  gap: 4px;
}

.seg-btn {
  border: none;
  border-radius: 999px;
  padding: 7px 12px;
  font-size: 13px;
  font-weight: 600;
  background: transparent;
  color: var(--text-secondary);
  cursor: pointer;
  transition: background-color 0.18s ease, color 0.18s ease;
}

.seg-btn.active {
  background: var(--bg-card);
  color: var(--text-primary);
  box-shadow: 0 2px 6px rgba(15, 23, 42, 0.08);
}

.metric-value.big {
  font-size: 20px;
  font-variant-numeric: tabular-nums;
}

.card-foot {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}

.link-btn {
  border: none;
  background: transparent;
  color: var(--accent);
  font-size: 13px;
  font-weight: 600;
  cursor: pointer;
  padding: 4px 2px;
  white-space: nowrap;
}

@media (max-width: 860px) {
  .two-col {
    grid-template-columns: 1fr;
  }
}
</style>

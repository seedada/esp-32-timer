<script setup lang="ts">
/**
 * 功能：仅在本地开发模式或 URL 带 ?preview=1 时显示的场景调试条，用于验证定时浅/深切换与异常状态。
 * 参数：modelValue 当前模拟场景对象；通过 update:modelValue 同步回父组件。
 * 用法：<PreviewToolbar v-model="scenario" />
 */
import { computed, ref } from 'vue';
import { WEATHER_PRESETS } from '../../services/mockData';
import type { PreviewScenario, WifiSimState } from '../../types/ui';
import { minutesToTimeString } from '../../utils/appearance';

const props = defineProps<{
  modelValue: PreviewScenario;
}>();

const emit = defineEmits<{
  'update:modelValue': [value: PreviewScenario];
}>();

const expanded = ref(true);

const timeLabel = computed(() => minutesToTimeString(props.modelValue.minutes));

function patch(partial: Partial<PreviewScenario>) {
  emit('update:modelValue', { ...props.modelValue, ...partial });
}

function setWifi(wifiState: WifiSimState) {
  patch({ wifiState });
}
</script>

<template>
  <section class="toolbar-card" aria-label="电脑端模拟场景调试条">
    <div class="toolbar-head">
      <div class="toolbar-title">
        <strong>电脑预览调试</strong>
        <span class="toolbar-note">仅开发 / ?preview=1 可见，真机后台自动隐藏</span>
      </div>
      <button type="button" class="chip-btn" @click="expanded = !expanded">
        {{ expanded ? '收起' : '展开' }}
      </button>
    </div>

    <div v-if="expanded" class="toolbar-body">
      <div class="control-group">
        <div class="control-row">
          <span class="control-label">模拟时间</span>
          <span class="control-value">{{ modelValue.timeSynced ? timeLabel : '未校时' }}</span>
        </div>
        <input
          type="range"
          min="0"
          max="1439"
          step="15"
          :value="modelValue.minutes"
          :disabled="!modelValue.timeSynced"
          class="range-input"
          @input="patch({ minutes: Number(($event.target as HTMLInputElement).value), timeSynced: true })"
        />
        <div class="chip-row">
          <button
            type="button"
            :class="['chip-btn', { active: modelValue.timeSynced }]"
            @click="patch({ timeSynced: !modelValue.timeSynced })"
          >
            {{ modelValue.timeSynced ? '已校时' : '模拟未校时' }}
          </button>
          <button
            type="button"
            class="chip-btn"
            @click="patch({ timeSynced: true, minutes: 9 * 60 + 30 })"
          >
            白天 09:30
          </button>
          <button
            type="button"
            class="chip-btn"
            @click="patch({ timeSynced: true, minutes: 20 * 60 + 30 })"
          >
            夜间 20:30
          </button>
        </div>
      </div>

      <div class="control-group">
        <span class="control-label">天气场景（预览图标与预报条）</span>
        <div class="chip-row wrap">
          <button
            v-for="preset in WEATHER_PRESETS"
            :key="preset.id"
            type="button"
            :class="['chip-btn', { active: modelValue.weatherPreset === preset.id }]"
            @click="patch({ weatherPreset: preset.id })"
          >
            {{ preset.label }}
          </button>
        </div>
      </div>

      <div class="control-group">
        <span class="control-label">硬件与网络状态模拟</span>
        <div class="chip-row wrap">
          <button
            type="button"
            :class="['chip-btn', { active: modelValue.sensorOnline }]"
            @click="patch({ sensorOnline: !modelValue.sensorOnline })"
          >
            BMP280 {{ modelValue.sensorOnline ? '正常' : '缺失' }}
          </button>
          <button
            type="button"
            :class="['chip-btn', { active: modelValue.tfMounted }]"
            @click="patch({ tfMounted: !modelValue.tfMounted })"
          >
            TF {{ modelValue.tfMounted ? '已挂载' : '未插卡' }}
          </button>
          <button
            type="button"
            :class="['chip-btn', { active: modelValue.wifiState === 'connected' }]"
            @click="setWifi('connected')"
          >
            已联网
          </button>
          <button
            type="button"
            :class="['chip-btn', { active: modelValue.wifiState === 'ap' }]"
            @click="setWifi('ap')"
          >
            热点模式
          </button>
          <button
            type="button"
            :class="['chip-btn', { active: modelValue.wifiState === 'offline' }]"
            @click="setWifi('offline')"
          >
            离线
          </button>
          <button
            type="button"
            :class="['chip-btn', { active: modelValue.showQrOverlay }]"
            @click="patch({ showQrOverlay: !modelValue.showQrOverlay })"
          >
            扫码配网画面
          </button>
        </div>
      </div>
    </div>
  </section>
</template>

<style scoped>
.toolbar-card {
  background: var(--bg-card);
  border-radius: var(--radius-lg);
  padding: 16px 18px;
  box-shadow: var(--shadow-card);
  display: flex;
  flex-direction: column;
  gap: 14px;
}

.toolbar-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
}

.toolbar-title {
  display: flex;
  flex-wrap: wrap;
  align-items: baseline;
  gap: 8px;
}

.toolbar-title strong {
  font-size: 14px;
}

.toolbar-note {
  font-size: 12px;
  color: var(--text-secondary);
}

.toolbar-body {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(220px, 1fr));
  gap: 16px;
}

.control-group {
  background: var(--bg-canvas);
  border-radius: var(--radius-md);
  padding: 12px;
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.control-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
}

.control-label {
  font-size: 12px;
  font-weight: 600;
  color: var(--text-secondary);
}

.control-value {
  font-size: 13px;
  font-weight: 700;
  color: var(--accent);
  font-variant-numeric: tabular-nums;
}

.chip-row {
  display: flex;
  align-items: center;
  gap: 6px;
}

.chip-row.wrap {
  flex-wrap: wrap;
}

.chip-btn {
  border: none;
  border-radius: 999px;
  padding: 6px 11px;
  font-size: 12px;
  font-weight: 600;
  background: var(--bg-card);
  color: var(--text-secondary);
  cursor: pointer;
  transition: background-color 0.18s ease, color 0.18s ease, transform 0.12s ease;
}

.chip-btn:hover {
  color: var(--text-primary);
}

.chip-btn.active {
  background: var(--accent);
  color: #ffffff;
}
</style>

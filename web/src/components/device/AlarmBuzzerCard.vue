<script setup lang="ts">
/**
 * 功能：整点报时、5 组闹钟与蜂鸣器试响/停音卡片（置于「设备」页内，留白分层、无分割线）。
 */
import { computed, ref, watch } from 'vue';
import type { AlarmConfig, AlarmRuntime, BuzzerPattern } from '../../types/alarm';

const props = defineProps<{
  config: AlarmConfig | null;
  runtime: AlarmRuntime | null;
  busy: boolean;
  feedbackText?: string;
  feedbackError?: boolean;
}>();

const emit = defineEmits<{
  save: [cfg: AlarmConfig];
  'test-beep': [pattern: BuzzerPattern];
  'stop-beep': [];
}>();

const DAY_LABELS = ['一', '二', '三', '四', '五', '六', '日'];
const PATTERNS: Array<{ id: BuzzerPattern; label: string }> = [
  { id: 'boot_short', label: '短提示' },
  { id: 'hourly_chime', label: '整点声' },
  { id: 'alarm_double', label: '闹钟双响' },
  { id: 'long_single', label: '长单响' },
];
const HOURS = Array.from({ length: 24 }, (_, i) => i);

const draft = ref<AlarmConfig | null>(null);
const localMsg = ref('');
const localErr = ref(false);

function cloneCfg(cfg: AlarmConfig): AlarmConfig {
  return {
    chimeEnabled: cfg.chimeEnabled,
    chimeStartHour: cfg.chimeStartHour,
    chimeEndHour: cfg.chimeEndHour,
    alarms: cfg.alarms.map((a) => ({ ...a })),
  };
}

watch(
  () => props.config,
  (val) => {
    draft.value = val ? cloneCfg(val) : null;
  },
  { immediate: true },
);

const isDirty = computed(
  () => Boolean(draft.value && props.config && JSON.stringify(draft.value) !== JSON.stringify(props.config)),
);

function pad(n: number): string {
  return String(n).padStart(2, '0');
}

function toTimeValue(hour: number, minute: number): string {
  return `${pad(hour)}:${pad(minute)}`;
}

function setAlarmTime(index: number, raw: string) {
  if (!draft.value) return;
  const parts = raw.split(':');
  if (parts.length !== 2) return;
  const h = Number(parts[0]);
  const m = Number(parts[1]);
  if (Number.isInteger(h) && Number.isInteger(m) && h >= 0 && h <= 23 && m >= 0 && m <= 59) {
    draft.value.alarms[index].hour = h;
    draft.value.alarms[index].minute = m;
  }
}

function toggleDay(index: number, bit: number) {
  if (!draft.value) return;
  draft.value.alarms[index].daysMask ^= 1 << bit;
}

function maskSummary(mask: number): string {
  if (mask === 0) return '仅一次';
  if (mask === 0x7f) return '每天';
  if (mask === 0x1f) return '工作日';
  if (mask === 0x60) return '周末';
  return DAY_LABELS.filter((_, i) => (mask & (1 << i)) !== 0).join(' ');
}

function handleSave() {
  if (!draft.value) return;
  localMsg.value = '';
  localErr.value = false;
  emit('save', cloneCfg(draft.value));
}

function handleReset() {
  if (props.config) {
    draft.value = cloneCfg(props.config);
    localMsg.value = '';
  }
}
</script>

<template>
  <article class="card alarm-card">
    <div class="card-head">
      <div>
        <h2 class="card-title">闹钟与整点报时</h2>
        <p class="muted">GPIO 33 无源蜂鸣器（2700 Hz），未校时前不自动响铃</p>
      </div>
      <span :class="['badge', runtime?.ringing ? 'warn' : runtime?.timeSynced ? 'ok' : 'warn']">
        {{ runtime?.ringing ? '响铃中' : runtime?.timeSynced ? '已校时' : '待校时' }}
      </span>
    </div>

    <div class="block">
      <div class="block-head">
        <span class="block-title">蜂鸣器试响与静音</span>
        <button type="button" class="soft-btn compact" :disabled="busy" @click="emit('stop-beep')">
          立即停音
        </button>
      </div>
      <div class="chip-row">
        <button
          v-for="p in PATTERNS"
          :key="p.id"
          type="button"
          class="soft-btn compact"
          :disabled="busy"
          @click="emit('test-beep', p.id)"
        >
          试响 · {{ p.label }}
        </button>
      </div>
    </div>

    <template v-if="draft">
      <div class="block">
        <div class="block-head">
          <div>
            <span class="block-title">整点报时</span>
            <p class="muted">在起止整点内（含首尾）响 1 声，支持跨午夜</p>
          </div>
          <button
            type="button"
            :class="['toggle', { on: draft.chimeEnabled }]"
            role="switch"
            :aria-checked="draft.chimeEnabled"
            @click="draft.chimeEnabled = !draft.chimeEnabled"
          >
            <span class="toggle-knob" />
          </button>
        </div>
        <div v-if="draft.chimeEnabled" class="hour-row">
          <label class="hour-box">
            <span class="mini-label">开始整点</span>
            <select v-model.number="draft.chimeStartHour" class="hour-select">
              <option v-for="h in HOURS" :key="`s-${h}`" :value="h">{{ pad(h) }}:00</option>
            </select>
          </label>
          <label class="hour-box">
            <span class="mini-label">结束整点</span>
            <select v-model.number="draft.chimeEndHour" class="hour-select">
              <option v-for="h in HOURS" :key="`e-${h}`" :value="h">{{ pad(h) }}:00</option>
            </select>
          </label>
        </div>
      </div>

      <div class="alarm-list">
        <div v-for="(item, idx) in draft.alarms" :key="idx" class="alarm-row">
          <div class="alarm-top">
            <div class="alarm-time-wrap">
              <input
                type="time"
                class="time-input"
                :value="toTimeValue(item.hour, item.minute)"
                @change="setAlarmTime(idx, ($event.target as HTMLInputElement).value)"
              />
              <span class="muted alarm-meta">闹钟 {{ idx + 1 }} · {{ maskSummary(item.daysMask) }}</span>
            </div>
            <button
              type="button"
              :class="['toggle', { on: item.enabled }]"
              role="switch"
              :aria-checked="item.enabled"
              @click="item.enabled = !item.enabled"
            >
              <span class="toggle-knob" />
            </button>
          </div>
          <div class="day-pills">
            <button
              v-for="(label, bit) in DAY_LABELS"
              :key="bit"
              type="button"
              :class="['day-pill', { active: (item.daysMask & (1 << bit)) !== 0 }]"
              @click="toggleDay(idx, bit)"
            >
              {{ label }}
            </button>
          </div>
        </div>
      </div>

      <div class="action-row">
        <span v-if="isDirty" class="muted">有未保存更改</span>
        <span v-else-if="feedbackText || localMsg" :class="['muted', { 'err-text': feedbackError || localErr }]">
          {{ feedbackText || localMsg }}
        </span>
        <span v-else class="muted">已与设备同步</span>
        <div class="btn-group">
          <button type="button" class="soft-btn compact" :disabled="!isDirty || busy" @click="handleReset">
            还原
          </button>
          <button type="button" class="primary-btn compact" :disabled="busy" @click="handleSave">
            {{ busy ? '保存中…' : '保存闹钟设置' }}
          </button>
        </div>
      </div>
    </template>
    <p v-else class="muted">暂未读取到闹钟配置。</p>
  </article>
</template>

<style scoped>
.alarm-card {
  gap: 14px;
}

.block,
.alarm-row {
  background: var(--bg-canvas);
  border-radius: var(--radius-md);
  padding: 12px;
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.block-head,
.alarm-top,
.action-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}

.block-title {
  font-size: 14px;
  font-weight: 700;
  color: var(--text-primary);
}

.chip-row,
.btn-group {
  display: flex;
  flex-wrap: wrap;
  gap: 8px;
}

.compact {
  padding: 7px 12px;
  font-size: 13px;
}

.hour-row {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 10px;
}

.hour-box {
  background: var(--bg-card);
  border-radius: 10px;
  padding: 8px 10px;
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.mini-label {
  font-size: 11px;
  color: var(--text-secondary);
}

.hour-select,
.time-input {
  border: none;
  background: transparent;
  color: var(--text-primary);
  font-family: inherit;
  font-weight: 700;
  font-variant-numeric: tabular-nums;
  outline: none;
}

.hour-select {
  font-size: 15px;
}

.alarm-list {
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.alarm-time-wrap {
  display: flex;
  align-items: baseline;
  gap: 8px;
  flex-wrap: wrap;
}

.time-input {
  font-size: 20px;
  padding: 0;
}

.alarm-meta {
  font-size: 12px;
}

.day-pills {
  display: flex;
  gap: 6px;
  flex-wrap: wrap;
}

.day-pill {
  width: 30px;
  height: 30px;
  border: none;
  border-radius: 50%;
  background: var(--bg-card);
  color: var(--text-secondary);
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.day-pill.active {
  background: var(--accent);
  color: #fff;
}

.toggle {
  width: 44px;
  height: 24px;
  border-radius: 999px;
  border: none;
  background: #cbd5e1;
  padding: 3px;
  cursor: pointer;
  flex-shrink: 0;
  transition: background-color 0.2s ease;
}

.toggle.on {
  background: var(--accent);
}

.toggle-knob {
  display: block;
  width: 18px;
  height: 18px;
  border-radius: 50%;
  background: #fff;
  box-shadow: 0 1px 3px rgba(15, 23, 42, 0.2);
  transition: transform 0.2s ease;
}

.toggle.on .toggle-knob {
  transform: translateX(20px);
}

.err-text {
  color: var(--warn-text);
}
</style>

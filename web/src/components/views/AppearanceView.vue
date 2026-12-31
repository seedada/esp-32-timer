<script setup lang="ts">
/**
 * 功能：外观与亮度设置页，提供 480x320 预览、定时浅/深切换、昼夜亮度、每日定时息屏及真机 30 秒试看。
 * 参数：draft 可编辑外观配置副本、previewData 实时渲染数据、appliedBrightness 当前亮度、screenOff 当前是否息屏。
 */
import { computed, ref, watch } from 'vue';
import { UI_DEFAULTS } from '../../generated/uiTokens';
import type { AppearanceMode, ClockPreviewData, ThemeKind, UiConfig, UiRuntimeState } from '../../types/ui';
import {
  brightnessToPercent,
  isScreenOffCrossDay,
  minutesToTimeString,
  parseTimeStringToMinutes,
  timeStringToMinutes,
  validateScreenOffSchedule,
} from '../../utils/appearance';
import ClockScreenPreview from '../preview/ClockScreenPreview.vue';

const props = withDefaults(
  defineProps<{
    draft: UiConfig;
    dirty: boolean;
    busy: boolean;
    offline: boolean;
    previewData: ClockPreviewData;
    runtime: UiRuntimeState | null;
    appliedBrightness: number;
    screenOff?: boolean;
    feedbackText: string;
    feedbackError: boolean;
  }>(),
  { screenOff: false },
);

const emit = defineEmits<{
  'update:draft': [value: UiConfig];
  save: [];
  reset: [];
  'preview-device': [theme: ThemeKind | null];
}>();

const lightTimeStr = computed(() => minutesToTimeString(props.draft.lightStartMinutes));
const darkTimeStr = computed(() => minutesToTimeString(props.draft.darkStartMinutes));

// 保留独立输入文本，避免浏览器清空 time 输入时被误转为 00:00。
const offStartText = ref(minutesToTimeString(props.draft.screenOffStartMinutes));
const offEndText = ref(minutesToTimeString(props.draft.screenOffEndMinutes));

watch(
  () => [props.draft.screenOffStartMinutes, props.draft.screenOffEndMinutes, props.draft.screenOffEnabled] as const,
  ([start, end, enabled], [prevStart, prevEnd]) => {
    if (!enabled || (start !== prevStart && parseTimeStringToMinutes(offStartText.value) !== start)) {
      offStartText.value = minutesToTimeString(start);
    }
    if (!enabled || (end !== prevEnd && parseTimeStringToMinutes(offEndText.value) !== end)) {
      offEndText.value = minutesToTimeString(end);
    }
  },
);

const parsedOffStart = computed(() => parseTimeStringToMinutes(offStartText.value));
const parsedOffEnd = computed(() => parseTimeStringToMinutes(offEndText.value));
const crossDay = computed(
  () =>
    parsedOffStart.value !== null &&
    parsedOffEnd.value !== null &&
    isScreenOffCrossDay(parsedOffStart.value, parsedOffEnd.value),
);

const screenOffError = computed(() => {
  if (!props.draft.screenOffEnabled) {
    return '';
  }
  if (parsedOffStart.value === null || parsedOffEnd.value === null) {
    return '请填写完整的息屏与亮屏时间';
  }
  return validateScreenOffSchedule(props.draft) ?? '';
});

const scheduleSummary = computed(() => {
  const start = minutesToTimeString(props.draft.screenOffStartMinutes);
  const end = minutesToTimeString(props.draft.screenOffEndMinutes);
  const nextDay = isScreenOffCrossDay(props.draft.screenOffStartMinutes, props.draft.screenOffEndMinutes);
  return `${start} – ${nextDay ? '次日 ' : ''}${end}`;
});

function patch(partial: Partial<UiConfig>) {
  emit('update:draft', { ...props.draft, ...partial });
}

function setMode(appearanceMode: AppearanceMode) {
  patch({ appearanceMode });
}

function onScreenOffTimeChange(field: 'start' | 'end', raw: string) {
  if (field === 'start') {
    offStartText.value = raw;
  } else {
    offEndText.value = raw;
  }
  const parsed = parseTimeStringToMinutes(raw);
  if (parsed === null) {
    return;
  }
  if (field === 'start') {
    patch({ screenOffStartMinutes: parsed });
  } else {
    patch({ screenOffEndMinutes: parsed });
  }
}

function onResetClick() {
  offStartText.value = minutesToTimeString(props.draft.screenOffStartMinutes);
  offEndText.value = minutesToTimeString(props.draft.screenOffEndMinutes);
  emit('reset');
}

function onSaveClick() {
  if (screenOffError.value) {
    return;
  }
  emit('save');
}
</script>

<template>
  <div class="two-col">
    <section class="preview-col">
      <div class="card sticky-preview">
        <div class="card-head">
          <div>
            <h2 class="card-title">实时效果预览</h2>
            <p class="muted">
              <template v-if="screenOff">当前展示：已息屏（背光关闭）</template>
              <template v-else>
                当前展示：{{ previewData.theme === 'light' ? '浅色模式' : '深色模式' }} · 背光 {{ brightnessToPercent(appliedBrightness) }}%
              </template>
            </p>
          </div>
          <span v-if="dirty" class="badge warn">未保存更改</span>
          <span v-else class="badge ok">已同步</span>
        </div>

        <div v-if="screenOff" class="screen-off-bezel" aria-label="480×320 屏幕息屏预览">
          <div class="screen-off-panel">
            <strong>已息屏</strong>
            <span>定时时段 {{ scheduleSummary }}</span>
            <small>背光已关闭 · 真机试看可临时亮屏 30 秒</small>
          </div>
        </div>
        <ClockScreenPreview
          v-else
          :data="previewData"
          :brightness-percent="brightnessToPercent(appliedBrightness)"
        />

        <div class="preview-actions">
          <button type="button" class="soft-btn" :disabled="busy || offline" @click="emit('preview-device', 'light')">
            真机试看浅色
          </button>
          <button type="button" class="soft-btn" :disabled="busy || offline" @click="emit('preview-device', 'dark')">
            真机试看深色
          </button>
          <button
            v-if="runtime?.previewActive"
            type="button"
            class="soft-btn"
            :disabled="busy || offline"
            @click="emit('preview-device', null)"
          >
            退出预览（{{ runtime.previewRemainingSeconds }}s）
          </button>
        </div>
      </div>
    </section>

    <section class="form-col">
      <article class="card">
        <h2 class="card-title">浅色 / 深色外观策略</h2>
        <div class="segmented wide" role="group" aria-label="外观模式">
          <button
            type="button"
            :class="['seg-btn', { active: draft.appearanceMode === 'auto' }]"
            @click="setMode('auto')"
          >
            自动定时
          </button>
          <button
            type="button"
            :class="['seg-btn', { active: draft.appearanceMode === 'light' }]"
            @click="setMode('light')"
          >
            固定浅色
          </button>
          <button
            type="button"
            :class="['seg-btn', { active: draft.appearanceMode === 'dark' }]"
            @click="setMode('dark')"
          >
            固定深色
          </button>
        </div>

        <div v-if="draft.appearanceMode === 'auto'" class="time-grid">
          <label class="field-box">
            <span class="field-label">切换为浅色（白天）</span>
            <input
              type="time"
              class="time-input"
              :value="lightTimeStr"
              @change="patch({ lightStartMinutes: timeStringToMinutes(($event.target as HTMLInputElement).value) })"
            />
          </label>
          <label class="field-box">
            <span class="field-label">切换为深色（夜间）</span>
            <input
              type="time"
              class="time-input"
              :value="darkTimeStr"
              @change="patch({ darkStartMinutes: timeStringToMinutes(($event.target as HTMLInputElement).value) })"
            />
          </label>
        </div>

        <div v-if="draft.appearanceMode === 'auto'" class="row-setting">
          <div>
            <strong>未校时兜底外观</strong>
            <p class="muted">设备尚未联网校时前暂用此外观</p>
          </div>
          <div class="segmented">
            <button
              type="button"
              :class="['seg-btn', { active: draft.fallbackTheme === 'light' }]"
              @click="patch({ fallbackTheme: 'light' })"
            >
              浅色
            </button>
            <button
              type="button"
              :class="['seg-btn', { active: draft.fallbackTheme === 'dark' }]"
              @click="patch({ fallbackTheme: 'dark' })"
            >
              深色
            </button>
          </div>
        </div>
      </article>

      <article class="card">
        <div class="card-head">
          <h2 class="card-title">屏幕背光亮度</h2>
          <button
            type="button"
            :class="['toggle', { on: draft.autoBrightness }]"
            role="switch"
            aria-label="自动调光"
            :aria-checked="draft.autoBrightness"
            @click="patch({ autoBrightness: !draft.autoBrightness })"
          >
            <span class="toggle-knob" />
          </button>
        </div>
        <p class="muted">
          {{ draft.autoBrightness ? '已开启随浅/深外观自动切换白天与夜间亮度' : '关闭自动调光，全天使用白天亮度' }}
        </p>

        <div class="slider-box">
          <div class="slider-head">
            <span>{{ draft.autoBrightness ? '白天亮度' : '固定亮度' }}</span>
            <strong>{{ brightnessToPercent(draft.dayBrightness) }}%（{{ draft.dayBrightness }}/{{ UI_DEFAULTS.maxBrightness }}）</strong>
          </div>
          <input
            type="range"
            class="range-input"
            :min="UI_DEFAULTS.minBrightness"
            :max="UI_DEFAULTS.maxBrightness"
            :value="draft.dayBrightness"
            @input="patch({ dayBrightness: Number(($event.target as HTMLInputElement).value) })"
          />
        </div>

        <div v-if="draft.autoBrightness" class="slider-box">
          <div class="slider-head">
            <span>夜间亮度</span>
            <strong>{{ brightnessToPercent(draft.nightBrightness) }}%（{{ draft.nightBrightness }}/{{ UI_DEFAULTS.maxBrightness }}）</strong>
          </div>
          <input
            type="range"
            class="range-input"
            :min="UI_DEFAULTS.minBrightness"
            :max="UI_DEFAULTS.maxBrightness"
            :value="draft.nightBrightness"
            @input="patch({ nightBrightness: Number(($event.target as HTMLInputElement).value) })"
          />
        </div>
        <p class="muted">最低限制为 {{ UI_DEFAULTS.minBrightness }}/{{ UI_DEFAULTS.maxBrightness }}，避免误设为 0 导致屏幕全黑看不清。</p>
      </article>

      <article class="card">
        <div class="card-head">
          <h2 class="card-title">定时息屏</h2>
          <button
            type="button"
            :class="['toggle', { on: draft.screenOffEnabled }]"
            role="switch"
            aria-label="定时息屏"
            :aria-checked="draft.screenOffEnabled"
            @click="patch({ screenOffEnabled: !draft.screenOffEnabled })"
          >
            <span class="toggle-knob" />
          </button>
        </div>
        <p class="muted">
          {{
            draft.screenOffEnabled
              ? '按设备北京时间每天关闭背光，闹钟与整点报时照常发声。真机试看可临时亮屏 30 秒。'
              : '开启后可在设定时段自动关闭背光，关闭后保留上次设置的时间。'
          }}
        </p>

        <div v-if="draft.screenOffEnabled" class="time-grid">
          <label class="field-box">
            <span class="field-label">息屏时间</span>
            <input
              type="time"
              class="time-input"
              :value="offStartText"
              @input="onScreenOffTimeChange('start', ($event.target as HTMLInputElement).value)"
              @change="onScreenOffTimeChange('start', ($event.target as HTMLInputElement).value)"
            />
          </label>
          <label class="field-box">
            <span class="field-label field-label-row">
              <span>亮屏时间</span>
              <span v-if="crossDay" class="next-day-tag">次日</span>
            </span>
            <input
              type="time"
              class="time-input"
              :value="offEndText"
              @input="onScreenOffTimeChange('end', ($event.target as HTMLInputElement).value)"
              @change="onScreenOffTimeChange('end', ($event.target as HTMLInputElement).value)"
            />
          </label>
        </div>
        <p v-if="screenOffError" class="feedback error" role="alert">{{ screenOffError }}</p>
      </article>

      <article class="card">
        <h2 class="card-title">时钟显示选项</h2>
        <div class="row-setting">
          <div>
            <strong>24 小时制</strong>
            <p class="muted">关闭后使用 12 小时制，并显示凌晨/上午/中午/下午/晚上</p>
          </div>
          <button
            type="button"
            :class="['toggle', { on: draft.use24Hour }]"
            role="switch"
            aria-label="24 小时制"
            :aria-checked="draft.use24Hour"
            @click="patch({ use24Hour: !draft.use24Hour })"
          >
            <span class="toggle-knob" />
          </button>
        </div>
        <div class="row-setting">
          <div>
            <strong>显示秒数</strong>
            <p class="muted">在主时间右侧显示较小字号秒数</p>
          </div>
          <button
            type="button"
            :class="['toggle', { on: draft.showSeconds }]"
            role="switch"
            aria-label="显示秒数"
            :aria-checked="draft.showSeconds"
            @click="patch({ showSeconds: !draft.showSeconds })"
          >
            <span class="toggle-knob" />
          </button>
        </div>
      </article>

      <div class="save-bar">
        <p v-if="feedbackText" :class="['feedback', { error: feedbackError }]">{{ feedbackText }}</p>
        <div class="save-buttons">
          <button type="button" class="soft-btn" :disabled="!dirty || busy" @click="onResetClick">
            还原
          </button>
          <button
            type="button"
            class="primary-btn"
            :disabled="busy || offline || Boolean(screenOffError)"
            @click="onSaveClick"
          >
            {{ busy ? '正在保存…' : '保存并应用到屏幕' }}
          </button>
        </div>
      </div>
    </section>
  </div>
</template>

<style scoped>
.two-col {
  display: grid;
  grid-template-columns: minmax(0, 1.15fr) minmax(0, 1fr);
  gap: 18px;
  align-items: start;
}

.preview-col,
.form-col {
  display: flex;
  flex-direction: column;
  gap: 16px;
}

@media (min-width: 861px) {
  .preview-col {
    order: 1;
    position: sticky;
    top: 20px;
  }
}

.preview-actions {
  display: flex;
  flex-wrap: wrap;
  gap: 8px;
}

.segmented {
  display: inline-flex;
  padding: 4px;
  border-radius: 999px;
  background: var(--bg-canvas);
  gap: 4px;
}

.segmented.wide {
  width: 100%;
  display: grid;
  grid-template-columns: repeat(3, 1fr);
}

.seg-btn {
  border: none;
  border-radius: 999px;
  padding: 8px 12px;
  font-size: 13px;
  font-weight: 600;
  background: transparent;
  color: var(--text-secondary);
  cursor: pointer;
}

.seg-btn.active {
  background: var(--bg-card);
  color: var(--text-primary);
  box-shadow: 0 2px 6px rgba(15, 23, 42, 0.08);
}

.time-grid {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 12px;
}

.field-box {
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

.field-label-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 6px;
}

.next-day-tag {
  font-size: 11px;
  font-weight: 700;
  padding: 1px 7px;
  border-radius: 999px;
  background: rgba(96, 165, 250, 0.16);
  color: var(--accent);
}

.time-input {
  border: none;
  background: transparent;
  color: var(--text-primary);
  font-size: 18px;
  font-weight: 700;
  font-family: inherit;
  font-variant-numeric: tabular-nums;
  outline: none;
}

.row-setting {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  padding: 12px;
  border-radius: var(--radius-md);
  background: var(--bg-canvas);
}

.row-setting strong {
  font-size: 14px;
}

.slider-box {
  background: var(--bg-canvas);
  border-radius: var(--radius-md);
  padding: 12px 14px;
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.slider-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  font-size: 13px;
  color: var(--text-secondary);
}

.slider-head strong {
  color: var(--text-primary);
  font-variant-numeric: tabular-nums;
}

.toggle {
  width: 46px;
  height: 26px;
  border-radius: 999px;
  border: none;
  background: #465f84;
  padding: 3px;
  cursor: pointer;
  position: relative;
  transition: background-color 0.2s ease;
  flex-shrink: 0;
}

.toggle.on {
  background: #226be0;
}

.toggle-knob {
  display: block;
  width: 20px;
  height: 20px;
  border-radius: 50%;
  background: #ffffff;
  box-shadow: 0 1px 3px rgba(15, 23, 42, 0.2);
  transition: transform 0.2s ease;
}

.toggle.on .toggle-knob {
  transform: translateX(20px);
}

.save-bar {
  background: var(--bg-card);
  border-radius: var(--radius-lg);
  padding: 16px;
  box-shadow: var(--shadow-card);
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.save-buttons {
  display: flex;
  justify-content: flex-end;
  gap: 10px;
}

.feedback {
  margin: 0;
  font-size: 13px;
  font-weight: 600;
  color: var(--ok-text);
}

.feedback.error {
  color: var(--warn-text);
}

@media (max-width: 860px) {
  .two-col {
    grid-template-columns: 1fr;
  }
}
</style>

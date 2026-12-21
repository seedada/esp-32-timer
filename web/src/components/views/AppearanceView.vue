<script setup lang="ts">
/**
 * 功能：外观与亮度设置页，提供所见即所得 480x320 预览、定时浅/深切换时间、昼夜亮度及真机 30 秒临时试看。
 * 参数：draft 可编辑外观配置副本、previewData 实时渲染数据、appliedBrightness 当前亮度。
 */
import { computed } from 'vue';
import { UI_DEFAULTS } from '../../generated/uiTokens';
import type { AppearanceMode, ClockPreviewData, ThemeKind, UiConfig, UiRuntimeState } from '../../types/ui';
import { brightnessToPercent, minutesToTimeString, timeStringToMinutes } from '../../utils/appearance';
import ClockScreenPreview from '../preview/ClockScreenPreview.vue';

const props = defineProps<{
  draft: UiConfig;
  dirty: boolean;
  busy: boolean;
  offline: boolean;
  previewData: ClockPreviewData;
  runtime: UiRuntimeState | null;
  appliedBrightness: number;
  feedbackText: string;
  feedbackError: boolean;
}>();

const emit = defineEmits<{
  'update:draft': [value: UiConfig];
  save: [];
  reset: [];
  'preview-device': [theme: ThemeKind | null];
}>();

const lightTimeStr = computed(() => minutesToTimeString(props.draft.lightStartMinutes));
const darkTimeStr = computed(() => minutesToTimeString(props.draft.darkStartMinutes));

function patch(partial: Partial<UiConfig>) {
  emit('update:draft', { ...props.draft, ...partial });
}

function setMode(appearanceMode: AppearanceMode) {
  patch({ appearanceMode });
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
              当前展示：{{ previewData.theme === 'light' ? '浅色模式' : '深色模式' }} · 背光 {{ brightnessToPercent(appliedBrightness) }}%
            </p>
          </div>
          <span v-if="dirty" class="badge warn">未保存更改</span>
          <span v-else class="badge ok">已同步</span>
        </div>

        <ClockScreenPreview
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
            退出预览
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
          <button type="button" class="soft-btn" :disabled="!dirty || busy" @click="emit('reset')">
            还原
          </button>
          <button type="button" class="primary-btn" :disabled="busy || offline" @click="emit('save')">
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

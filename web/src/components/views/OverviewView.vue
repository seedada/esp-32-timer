<script setup lang="ts">
import { computed, ref, watch } from 'vue';
import type { SystemInfo } from '../../types/device';
import type { AppearanceMode, ClockPreviewData, ThemeKind, UiConfig, UiRuntimeState } from '../../types/ui';
import { brightnessToPercent, formatUptimeClock } from '../../utils/appearance';
import { readings } from '../../utils/monitor';
import ClockScreenPreview from '../preview/ClockScreenPreview.vue';

// systemInfo 每轮成功请求才替换，previewData 则每秒更新。只监听前者，避免把时钟跳秒记作硬件采样。
const props = defineProps<{
  previewData: ClockPreviewData;
  systemInfo: SystemInfo;
  config: UiConfig;
  runtime: UiRuntimeState | null;
  appliedBrightness: number;
  screenOff?: boolean;
  busy: boolean;
  offline: boolean;
  demo: boolean;
}>();
const emit = defineEmits<{
  'quick-mode': [mode: AppearanceMode];
  'preview-device': [theme: ThemeKind | null];
  'goto-appearance': [];
}>();
const modes = { auto: '自动定时', light: '固定浅色', dark: '固定深色' };
const meters = [
  ['CPU 负载估算', '#479aff', 'M5 5h14v14H5zM9 9h6v6H9zM9 2v3m6-3v3M9 19v3m6-3v3M2 9h3m-3 6h3m14-6h3m-3 6h3'],
  ['堆内存', '#20dbb1', 'M2 6h20v11H2zM6 10v3m4-3v3m4-3v3m4-3v3M6 17v2m4-2v2m4-2v2m4-2v2'],
  ['Wi-Fi 信号', '#b184ff', 'M2 8q10-9 20 0M5 12q7-6 14 0M8 16q4-4 8 0M12 20v-1'],
];
const brightness = computed(() => brightnessToPercent(props.appliedBrightness));
const series = ref<number[][]>([[], [], []]);
let last = 0;
watch(() => [props.systemInfo, props.offline] as const, ([info, offline], previous) => {
  const now = Date.now();
  const reset = now - last > 7500 || (previous && info.uptimeSeconds < previous[0].uptimeSeconds);
  last = now;
  readings(info).forEach((value, i) => {
    const points = series.value[i];
    if (reset || offline || value == null) points.length = 0;
    if (offline || value == null) return;
    // 只有明确标为电脑模拟预览时才演示曲线形态；设备首次连接只显示一个采样点。
    if (props.demo && !points.length) {
      for (let k = 20; k > 0; --k) points.push(value + Math.round(Math.sin(k * 4) * [5, 1, 3][i]) + (i === 0 && k === 13 ? 49 : 0));
    }
    points.push(value);
    if (points.length > 21) points.shift();
  });
}, { immediate: true });

/** RSSI 是负数，映射到与百分比共用的图框。例如 heightY(-50) 位于图框中线。 */
function heightY(value: number) {
  return 42 - Math.max(0, value < 0 ? 100 + value : value) * 0.4;
}
const weather = computed(() => {
  const p = props.previewData;
  return p.weatherLoading ? '同步中' : p.weatherError ? '待重试' : p.weatherValid ? '已同步' : '待获取';
});
</script>

<template>
  <div class="dashboard">
    <div class="meters">
      <article v-for="([label, color, icon], i) in meters" :key="label" class="card meter" :style="{ '--ink': color }">
        <svg class="glyph" viewBox="0 0 24 24" aria-hidden="true"><path :d="icon" /></svg>
        <div>
          {{ label }}
          <strong>{{ series[i].at(-1) ?? '—' }}<small v-if="series[i].length">{{ i === 2 ? ' dBm' : '%' }}</small></strong>
        </div>
        <svg v-if="series[i].length" class="pulse" viewBox="-3 0 126 46" preserveAspectRatio="none" aria-hidden="true">
          <polyline :points="series[i].map((n,k,a) => `${126 + (k-a.length)*6},${heightY(n)}`).join(' ')" />
          <circle cx="120" :cy="heightY(series[i][series[i].length-1])" r="2" fill="currentColor" />
        </svg>
      </article>
    </div>
    <section class="card climate">
      <div class="card-head">
        <h2>室内环境</h2>
        <span class="badge">{{ previewData.sensorModel || '未检测到' }}</span>
      </div>
      <div class="room">
        <div>温度<strong>{{ previewData.sensorValid ? previewData.indoorTempC?.toFixed(1) ?? '—' : '—' }}<small> °C</small></strong></div>
        <div v-if="previewData.indoorHumidityPct != null">湿度<strong>{{ previewData.indoorHumidityPct }}<small>%</small></strong></div>
        <div v-if="previewData.indoorPressureKpa != null">气压<strong>{{ previewData.indoorPressureKpa.toFixed(2) }}<small> kPa</small></strong></div>
      </div>
      <div class="card-head">天气同步 <b>{{ previewData.weatherProviderLabel || (demo ? '模拟天气' : '未配置') }} · {{ weather }}</b></div>
      <span v-if="previewData.weatherError" class="badge warn">{{ previewData.weatherError }}</span>
      <div class="card-head">处理器 <b>{{ systemInfo.chipModel }}<template v-if="systemInfo.cpuMHz"> · {{ systemInfo.cpuMHz }} MHz</template></b></div>
      <div class="card-head">可用堆内存 <b>{{ Math.round(systemInfo.freeHeapBytes / 1024) }} KiB</b></div>
      <div class="card-head">无线网络 <b>{{ systemInfo.wifiConnected ? '已连接' : '未连接' }}</b></div>
    </section>
    <section class="card display">
      <div class="card-head"><h2>屏幕预览</h2><span>480 × 320</span></div>
      <div v-if="screenOff" class="screen-off-bezel" aria-label="480×320 屏幕已息屏">
        <div class="screen-off-panel">
          <strong>已息屏</strong>
          <span>定时息屏中 · 背光已关闭</span>
        </div>
      </div>
      <ClockScreenPreview v-else :data="previewData" :brightness-percent="brightness" />
      <div class="card-head">屏幕亮度 <b>{{ screenOff ? '已息屏' : `${brightness}%` }}</b></div>
      <div class="level"><div :style="{ width: (screenOff ? 0 : brightness) + '%' }"></div></div>
      <button @click="emit('goto-appearance')">外观设置 ›</button>
    </section>
    <section class="card modes">
      <div class="card-head">
        <h2>快捷外观</h2>
        <button :disabled="busy" @click="emit('preview-device', previewData.theme === 'light' ? 'dark' : 'light')">
          真机试看{{ previewData.theme === 'light' ? '深色' : '浅色' }}
          <template v-if="runtime?.previewActive"> · {{ runtime.previewRemainingSeconds }}s</template>
        </button>
      </div>
      <div role="group" aria-label="快捷外观模式">
        <button v-for="(name, mode) in modes" :key="mode" :disabled="busy" :aria-pressed="config.appearanceMode === mode" @click="emit('quick-mode', mode)">{{ name }}</button>
      </div>
    </section>
    <footer><span>{{ demo ? '● 模拟预览' : offline ? '设备离线' : '● 设备在线' }}</span><span>{{ systemInfo.ipAddress }}</span><span>运行 {{ formatUptimeClock(previewData.uptimeSeconds) }}</span><span>v{{ systemInfo.firmwareVersion }}</span></footer>
  </div>
</template>

<style>
.dashboard,.meters {display:grid; gap:16px; grid-template-columns:minmax(0,1.12fr) minmax(0,1fr)}
.dashboard {font-size:14px; font-variant-numeric:tabular-nums}
.dashboard>.card {justify-content:space-between}
.dashboard h2 {font-size:19px;margin:0}
.dashboard .card-head {align-items:center; flex-wrap:wrap}
.meters,.dashboard footer {grid-column:1/-1}
.meters {grid-template-columns:repeat(3,minmax(0,1fr))}
.dashboard .meter,.room,.dashboard footer,.modes [role] {display:flex; align-items:center; gap:12px; flex-direction:row}
.dashboard .meter {justify-content:start; font-weight:600; white-space:nowrap}
.meter svg {color:var(--ink);fill:none;stroke:currentColor;stroke-linejoin:round;stroke-linecap:round;stroke-width:1.8}
.glyph {width:52px; padding:12px; background:color-mix(in srgb,currentColor 13%,transparent); border-radius:14px; flex:none}
.pulse {min-width:0;flex:1; height:50px;filter:drop-shadow(0 4px 5px var(--ink))}
.meter strong,.room strong {display:block;font:700 clamp(26px,2.5vw,40px)/1.2 'Segoe UI',sans-serif;color:white}
.dashboard small {font-size:.55em}
.room {flex-wrap:wrap; padding:14px 0;color:var(--accent)}
.room>div,.modes [role] button {flex:1}
.climate .card-head:not(:first-child),.display span,.dashboard footer {color:var(--text-secondary)}
.dashboard b {color:white; font-weight:500}
.climate .warn {white-space:normal;overflow-wrap:anywhere}
.display {grid-column:2;grid-row:2/4}
.level {height:6px;background:#244576;border-radius:8px;margin-top:-8px}
.level div {background:linear-gradient(90deg,#16d3ad,#57afff);height:100%;border-radius:inherit}
.dashboard button {color:#a8d3ff;background:#1a4076;border:none;border-radius:10px;padding:11px 5px;cursor:pointer;font-weight:600;transition:background .2s}
.dashboard button:hover,.dashboard [aria-pressed=true] {color:white;background:#226be0}
.dashboard button:disabled {opacity:.55;cursor:default}
.modes .card-head button {background:transparent;color:var(--accent);padding:4px}
.dashboard footer {flex-wrap:wrap;font-size:13px;gap:8px 24px}
.dashboard footer span:first-child {color:#4fe7c4}
.dashboard footer span:last-child {margin-left:auto}
@media(max-width:900px){
  .dashboard .meter {padding:14px;gap:8px}
  .glyph {width:38px;padding:8px}
}
@media(max-width:767px){
  .dashboard {grid-template-columns:100%;gap:12px}
  .display {grid-column:1;grid-row:2}
  .meters {gap:6px}
  .dashboard .meter {display:block;font-size:12px;padding:12px 8px}
  .meter strong {font-size:22px}
  .glyph {display:none}
  .pulse {width:100%;height:32px;display:block}
  .dashboard>.card {padding:16px}
  .modes [role] {gap:4px}
}
</style>

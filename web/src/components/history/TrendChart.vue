<script setup lang="ts">
/**
 * 功能：零依赖自适应原生 SVG 折线图，用于严格控制在 75 KiB Gzip 网页预算内展示历史趋势。
 * 约束：缺测点（null）自然断线绝不补零；不使用装饰性横线分隔卡片区块。
 */
import { computed, ref } from 'vue';

export interface ChartSeriesItem {
  name: string;
  color: string;
  values: Array<number | null>;
}

const props = defineProps<{
  title: string;
  unit: string;
  labels: string[];
  series: ChartSeriesItem[];
  emptyText?: string;
}>();

const W = 560;
const H = 164;
const PAD_L = 42;
const PAD_R = 14;
const PAD_T = 16;
const PAD_B = 26;

const activeIdx = ref<number | null>(null);

const allValid = computed(() => {
  const vals: number[] = [];
  for (const s of props.series) {
    for (const v of s.values) {
      if (v !== null && Number.isFinite(v)) vals.push(v);
    }
  }
  return vals;
});

const bounds = computed(() => {
  const vals = allValid.value;
  if (vals.length === 0) return { min: 0, max: 1 };
  let min = Math.min(...vals);
  let max = Math.max(...vals);
  if (min === max) {
    min -= 1;
    max += 1;
  } else {
    const pad = (max - min) * 0.14;
    min -= pad;
    max += pad;
  }
  return { min, max };
});

function xOf(idx: number): number {
  const count = props.labels.length;
  if (count <= 1) return PAD_L + (W - PAD_L - PAD_R) / 2;
  return PAD_L + (idx / (count - 1)) * (W - PAD_L - PAD_R);
}

function yOf(val: number): number {
  const { min, max } = bounds.value;
  const ratio = (val - min) / (max - min);
  return H - PAD_B - ratio * (H - PAD_T - PAD_B);
}

const paths = computed(() =>
  props.series.map((s) => {
    let d = '';
    let drawing = false;
    for (let i = 0; i < s.values.length; i++) {
      const v = s.values[i];
      if (v === null || !Number.isFinite(v)) {
        drawing = false;
        continue;
      }
      const x = xOf(i).toFixed(1);
      const y = yOf(v).toFixed(1);
      d += drawing ? ` L${x},${y}` : ` M${x},${y}`;
      drawing = true;
    }
    return { name: s.name, color: s.color, d: d.trim() };
  }),
);

const shortLabels = computed(() => {
  const n = props.labels.length;
  if (n === 0) return [];
  const picks = n <= 3 ? props.labels.map((_, i) => i) : [0, Math.floor((n - 1) / 2), n - 1];
  return picks.map((idx) => ({
    x: xOf(idx),
    text: (props.labels[idx] || '').slice(5, 16) || props.labels[idx],
  }));
});

function formatNum(v: number | null | undefined): string {
  if (v === null || v === undefined || !Number.isFinite(v)) return '--';
  return `${Math.round(v * 100) / 100} ${props.unit}`;
}

function handlePointer(event: MouseEvent | TouchEvent) {
  const count = props.labels.length;
  if (count === 0) return;
  const svg = event.currentTarget as SVGSVGElement | null;
  if (!svg) return;
  const rect = svg.getBoundingClientRect();
  const clientX = 'touches' in event ? event.touches[0]?.clientX ?? rect.left : event.clientX;
  const ratio = Math.max(0, Math.min(1, (clientX - rect.left) / Math.max(1, rect.width)));
  const svgX = ratio * W;
  const norm = (svgX - PAD_L) / Math.max(1, W - PAD_L - PAD_R);
  activeIdx.value = Math.max(0, Math.min(count - 1, Math.round(norm * Math.max(0, count - 1))));
}
</script>

<template>
  <div class="chart-card">
    <div class="chart-head">
      <div class="chart-title">{{ title }}</div>
      <div class="legend">
        <span v-for="s in series" :key="s.name" class="legend-item">
          <i class="dot" :style="{ background: s.color }" />
          {{ s.name }}
        </span>
      </div>
    </div>

    <div v-if="allValid.length === 0" class="chart-empty">
      {{ emptyText || '暂无有效数据点' }}
    </div>
    <template v-else>
      <svg
        class="chart-svg"
        :viewBox="`0 0 ${W} ${H}`"
        role="img"
        :aria-label="title"
        @mousemove="handlePointer"
        @touchstart.passive="handlePointer"
        @touchmove.passive="handlePointer"
        @mouseleave="activeIdx = null"
      >
        <rect :x="PAD_L" :y="PAD_T" :width="W - PAD_L - PAD_R" :height="H - PAD_T - PAD_B" rx="10" class="plot-bg" />
        <text :x="PAD_L - 6" :y="PAD_T + 9" text-anchor="end" class="axis-txt">{{ bounds.max.toFixed(1) }}</text>
        <text :x="PAD_L - 6" :y="H - PAD_B" text-anchor="end" class="axis-txt">{{ bounds.min.toFixed(1) }}</text>
        <path
          v-for="p in paths"
          :key="p.name"
          :d="p.d"
          :stroke="p.color"
          stroke-width="2.4"
          stroke-linecap="round"
          stroke-linejoin="round"
          fill="none"
        />
        <template v-if="activeIdx !== null">
          <line
            :x1="xOf(activeIdx)"
            :y1="PAD_T"
            :x2="xOf(activeIdx)"
            :y2="H - PAD_B"
            stroke="#94a3b8"
            stroke-width="1"
            stroke-dasharray="3 3"
          />
          <circle
            v-for="s in series"
            :key="`${s.name}-pt`"
            v-show="s.values[activeIdx] !== null && s.values[activeIdx] !== undefined"
            :cx="xOf(activeIdx)"
            :cy="yOf(s.values[activeIdx] ?? 0)"
            r="4"
            :fill="s.color"
            stroke="#fff"
            stroke-width="1.6"
          />
        </template>
        <text
          v-for="(lbl, idx) in shortLabels"
          :key="idx"
          :x="lbl.x"
          :y="H - 8"
          :text-anchor="idx === 0 ? 'start' : idx === shortLabels.length - 1 ? 'end' : 'middle'"
          class="axis-txt"
        >
          {{ lbl.text }}
        </text>
      </svg>

      <div v-if="activeIdx !== null" class="tooltip-row">
        <span class="tip-time">{{ labels[activeIdx] }}</span>
        <span v-for="s in series" :key="`${s.name}-tip`" class="tip-val" :style="{ color: s.color }">
          {{ s.name }}：{{ formatNum(s.values[activeIdx]) }}
        </span>
      </div>
    </template>
  </div>
</template>

<style scoped>
.chart-card {
  background: var(--bg-canvas);
  border-radius: var(--radius-md);
  padding: 12px 14px;
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.chart-head {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
}

.chart-title {
  font-size: 13px;
  font-weight: 700;
}

.legend {
  display: inline-flex;
  align-items: center;
  gap: 10px;
  font-size: 12px;
  color: var(--text-secondary);
}

.legend-item {
  display: inline-flex;
  align-items: center;
  gap: 4px;
}

.dot {
  width: 8px;
  height: 8px;
  border-radius: 999px;
}

.chart-svg {
  width: 100%;
  height: auto;
  display: block;
  touch-action: pan-y;
}

.plot-bg {
  fill: rgba(255, 255, 255, 0.72);
}

.axis-txt {
  fill: var(--text-secondary);
  font-size: 10px;
}

.chart-empty {
  padding: 20px 10px;
  text-align: center;
  font-size: 12px;
  color: var(--text-secondary);
}

.tooltip-row {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 10px;
  font-size: 12px;
  background: var(--bg-card);
  border-radius: 10px;
  padding: 6px 10px;
}

.tip-time {
  color: var(--text-secondary);
  font-weight: 600;
}

.tip-val {
  font-weight: 700;
}
</style>

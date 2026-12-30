<script setup lang="ts">
import { computed, ref, watch } from 'vue';
import { trend, type Field } from '../../utils/trend';
import type { HistorySamplePoint } from '../../types/history';

/** rows 为时间升序记录，keys 依次为室内、室外。例：温度传 ['indoorC','outdoorC']。
 * step、interval 均以毫秒计。断电形成的长空档不能用直线连接成连续观测。 */
const props = defineProps<{ rows: HistorySamplePoint[]; keys: Field[]; title: string; unit: string; step: number; interval: number }>();
const cursor = ref(-1);
const lines = computed(() => props.keys.map((key,i) => ({
  ...trend(props.rows,key,props.step), name: i ? '室外' : '室内', color: props.keys.length === 1 ? '#57e1bc' : i ? '#65c3ff' : '#ffad86',
})).filter(s => s.points.length));
watch(lines, () => cursor.value = -1);
const times = computed(() => lines.value[0]?.points.map(p => p[0]) ?? []);
const range = computed(() => {
  const lo = Math.min(...lines.value.map(s => s.min));
  const hi = Math.max(...lines.value.map(s => s.max));
  const pad = Math.max((hi-lo)*.12, props.unit === 'kPa' ? .01 : .5);
  return [lo-pad,hi+pad];
});
function x(t:number) {
  const a = times.value;
  return a[0] === a.at(-1) ? 500 : 5+990*(t-a[0])/(a[a.length-1]-a[0]);
}
function y(v:number) { return 150*(range.value[1]-v)/(range.value[1]-range.value[0]); }
function fmt(v:number|null) { return v == null ? '—' : v.toFixed(props.unit === 'kPa' ? 2 : 1); }
function label(t:number) { return new Date(t).toISOString().slice(5,19).replace('T',' '); }
// 单独的样本也要可见，零长度圆头线段不用为每个点创建 DOM 节点。
const paths = computed(() => lines.value.map(s => {
  let last = -Infinity;
  // 老文件的采样周期可能不同于当前设置；相邻两段都更长时按局部周期画线。
  return s.points.map(([t,v],i) => {
    if (v === null) { last = -Infinity; return ''; }
    const before = last - (s.points[i-2]?.[0] ?? last);
    const after = (s.points[i+1]?.[0] ?? t) - t;
    const cadence = [before,after].find(d => d>0 && Math.abs(d-(t-last))<d*.1);
    const gap = t-last > Math.max(props.step,props.interval,cadence ?? 0)*1.6;
    last = t;
    return `${gap?'M':'L'}${x(t).toFixed(2)} ${y(v).toFixed(2)}${gap?'h0':''}`;
  }).join('');
}));
/** 将触摸或鼠标位置按真实时间吸附到最近的点，例如中间缺一小时也不会错位。 */
function locate(e:PointerEvent) {
  const rect = (e.currentTarget as Element).getBoundingClientRect();
  const pos = (e.clientX-rect.left)*1000/rect.width;
  cursor.value = times.value.reduce((best,t,i) => Math.abs(x(t)-pos)<Math.abs(x(times.value[best])-pos)?i:best,0);
}
</script>
<template>
  <article class="card" v-if="lines.length || unit !== 'kPa'">
    <div class="card-head">
      <h2 class="card-title">{{ title }} <small>{{ unit }}</small></h2>
      <span v-if="cursor>=0">{{ label(times[cursor]) }}</span>
      <small v-else>{{ step ? `每 ${step/3600000} 小时均值` : '原始采样' }}</small>
    </div>
    <p v-if="!lines.length" class="muted">这段时间没有{{ title }}记录</p>
    <template v-else>
      <div class="legend">
        <span v-for="s in lines" :key="s.name">
          <b :style="{color:s.color}">● {{ s.name }}</b>
          <template v-if="cursor<0"> 最高 {{ fmt(s.max) }}　最低 {{ fmt(s.min) }}　平均 {{ fmt(s.avg) }}</template>
          <b v-else> {{ fmt(s.points[cursor][1]) }} {{ unit }}</b>
        </span>
      </div>
      <div class="plot">
        <div class="scale"><span v-for="f in [1,.5,0]" :key="f">{{ fmt(range[0]+(range[1]-range[0])*f) }}</span></div>
        <svg viewBox="0 0 1000 150" preserveAspectRatio="none" :aria-label="title" @pointerdown="locate" @pointermove="locate" @pointerup="$event.pointerType === 'touch' && (cursor=-1)" @pointerleave="cursor=-1" @pointercancel="cursor=-1">
          <path v-for="(d,i) in paths" :key="i" :d="d" :stroke="lines[i].color" fill="none" stroke-width="2.6" stroke-linecap="round" stroke-linejoin="round" vector-effect="non-scaling-stroke"/>
          <path v-if="cursor>=0" :d="`M${x(times[cursor])} 0v150`" stroke="#ffffffaa" vector-effect="non-scaling-stroke"/>
        </svg>
        <div class="ticks"><span v-for="f in (times[0]===times.at(-1)?[0]:[0,.5,1])" :key="f">{{ label(times[0]+(times[times.length-1]-times[0])*f) }}</span></div>
      </div>
    </template>
  </article>
</template>
<style scoped>
.legend,.scale,.ticks{display:flex;justify-content:space-between;color:var(--text-secondary);font-size:12px}
.legend{flex-wrap:wrap;gap:8px 32px;justify-content:flex-start;font-size:13px}
.plot{display:grid;grid-template-columns:auto 1fr;gap:10px}
.scale{flex-direction:column;text-align:right}
svg{width:100%;height:150px;touch-action:pan-y;cursor:crosshair;background:linear-gradient(#61baff09,#61baff00)}
.ticks{grid-column:2}
@media(max-width:550px){.ticks span:nth-child(2){display:none}.legend{font-size:12px}}
</style>

<script setup lang="ts">
import { computed, onUnmounted, ref, shallowRef, watch } from 'vue';
import TrendChart from '../history/TrendChart.vue';
import { historyCache, historyRange, loadHistoryStatus } from '../../services/historyApi';
import type { HistorySamplePoint, HistoryStatus } from '../../types/history';
import type { SystemInfo } from '../../types/device';
import type { WeatherState } from '../../types/network';
import type { Field } from '../../utils/trend';

/** sensor 和 weather 复用总览的实时读数，日期筛选只影响历史，不把最后一条记录当作当前值。 */
const props = defineProps<{ isMock:boolean; sensor:SystemInfo['sensor']; weather?:WeatherState }>();
const emit = defineEmits<{settings:[]}>();
const columns: Field[] = ['indoorC','outdoorC','indoorHum','outdoorHum','pressureKpa'];
const names = ['室内温度','室外温度','室内湿度','室外湿度','大气压'];
const units = ['°C','°C','%','%','kPa'];
const charts = [columns.slice(0,2),columns.slice(2,4),columns.slice(4)];
const live = computed(() => {
  const s = props.sensor, w = props.weather;
  const valid = w?.valid && (props.isMock || Date.now()/1000-w.updatedEpoch <= 3600);
  return [s.temperatureC,valid?w.tempC:null,s.humidityPct,valid && w.hasHumidity?w.humidityPct:null,s.pressureKpa];
});
function value(n:number|null,i:number) { return n == null ? '—' : n.toFixed(i===4?2:i<2?1:0); }
const status = ref<HistoryStatus>();
const rows = shallowRef<HistorySamplePoint[]>([]);
const page = ref(0);
const size = 20;
const visible = computed(() => {
  const end = rows.value.length - page.value*size;
  return rows.value.slice(Math.max(0,end-size),end).reverse();
});
const day = 86400000;
const preset = ref(0);
const start = ref(''), end = ref('');
const loading = ref(false), error = ref('');
const unknown = ref<string[]>([]);
const cache = historyCache();
const span = computed(() => (Date.parse(end.value)-Date.parse(start.value))/day+1);
const step = computed(() => span.value>7 ? 21600000 : span.value>1 ? 3600000 : 0);
// 设备使用北京时间，国外浏览器也应定位到同一个日志日。例如 choose(1) 只查昨天。
function choose(i:number) {
  preset.value = i;
  if (i===4) return;
  const date = (ago:number) => new Date(Date.now()+28800000-ago*day).toISOString().slice(0,10);
  start.value = date([0,1,6,29][i]);
  end.value = date(i===1?1:0);
}
choose(0);
let controller:AbortController | undefined;
let timer:number;
/** 切换日期时取消尚未读取的分块，慢响应不能替换新范围。定时更新保留当前页。 */
async function query(refresh=false) {
  controller?.abort();
  clearTimeout(timer);
  const {signal} = controller = new AbortController();
  if (!refresh) { rows.value = []; page.value = 0; unknown.value = []; error.value = ''; }
  loading.value = !refresh;
  try {
    if (!(span.value>=1 && span.value<=31)) throw Error('请选择起止有序、最多 31 天的日期范围');
    const info = await loadHistoryStatus(props.isMock);
    if (signal.aborted) return;
    status.value = info;
    const data = await historyRange(start.value,end.value,props.isMock,info.tfMounted,signal,cache);
    if (signal.aborted) return;
    rows.value = data.rows;
    unknown.value = data.unknown;
    error.value = data.failed.length ? `记录不完整，读取失败：${data.failed.join('、')}` : '';
    if (page.value*size >= data.rows.length) page.value = 0;
  } catch (e) {
    if (!signal.aborted) error.value = (rows.value.length ? '显示上次结果，' : '') + String(e);
  } finally {
    // 断网不能中断后续刷新；旧查询被取消时不得重新挂上定时器。
    if (!signal.aborted) {
      loading.value = false;
      const retry = !!error.value && span.value>=1 && span.value<=31;
      if (retry || (preset.value!==1 && preset.value!==4)) timer = window.setTimeout(() => {
        const previous = end.value;
        if (preset.value!==1 && preset.value!==4) choose(preset.value);
        if (end.value===previous) void query(true);
      },retry ? 30000 : (status.value?.intervalSec ?? 600)*1000);
    }
  }
}
watch([start,end,preset],()=>void query(),{immediate:true});
onUnmounted(()=>{controller?.abort();clearTimeout(timer);});
/** 导出全部原始采样而不是当前页或分桶均值。仅输出时间和数值，缺测留空。 */
function download() {
  const csv = ['时间,'+names.map((n,i)=>n+'('+units[i]+')').join(','), ...rows.value.map(r=>[r.time,...columns.map(k=>r[k])].join(','))];
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob(['\uFEFF',csv.join('\r\n')],{type:'text/csv;charset=utf-8'}));
  a.download = `${start.value}_${end.value}.csv`;
  a.click();
  setTimeout(()=>URL.revokeObjectURL(a.href),1000);
}
</script>
<template>
  <section class="records">
    <article class="card">
      <div class="card-head">
        <h2 class="card-title">实时环境</h2>
        <template v-if="status">
          <button v-if="status.lastWriteError" class="soft-btn" @click="emit('settings')">写入异常：{{ status.lastWriteError }} · 记录设置 →</button>
          <span class="badge ok" v-else-if="status.tfMounted && status.writeEnabled && !status.writeFaulted">长期保存 · 每 {{ status.intervalSec/60 }} 分钟</span>
          <button v-else class="soft-btn" @click="emit('settings')">{{ status.writeFaulted?'写入异常':'仅本次开机' }} · 记录设置 →</button>
        </template>
      </div>
      <div class="readings"><div v-for="(name,i) in names" :key="name"><small>{{ name }}</small><strong>{{ value(live[i],i) }} <small>{{ units[i] }}</small></strong></div></div>
    </article>
    <div class="card-head">
      <div class="ranges"><button v-for="(text,i) in ['今天','昨天','近 7 天','近 30 天','自定义']" :key="i" :class="preset===i?'primary-btn':'soft-btn'" @click="choose(i)">{{ text }}</button></div>
      <button class="soft-btn" :disabled="!rows.length" @click="download">导出 CSV</button>
    </div>
    <div v-if="preset===4" class="ranges"><input class="soft-btn" type="date" aria-label="开始日期" v-model="start"> 至 <input class="soft-btn" type="date" aria-label="结束日期" v-model="end"></div>
    <div v-if="error" class="error-box">{{ error }} <button class="soft-btn" @click="query(true)">重试</button></div>
    <div v-for="path in unknown" :key="path" class="error-box">格式未识别，未计入统计：<a class="soft-btn" :href="`/api/history/download?path=${encodeURIComponent(path)}`" download>下载原文件 {{ path }}</a></div>
    <article v-if="!rows.length && !error && !unknown.length" class="card">{{ loading?'正在读取记录…':'所选日期暂无记录' }}</article>
    <template v-if="rows.length">
      <TrendChart v-for="(keys,i) in charts" :key="i" :rows="rows" :keys="keys" :title="['温度趋势','湿度趋势','气压趋势'][i]" :unit="units[i*2]" :step="step" :interval="(status?.intervalSec || 600)*1000" />
      <article class="card">
        <div class="card-head"><h2 class="card-title">历史明细 <small>{{ rows.length }} 条</small></h2>
          <div class="ranges"><button class="soft-btn" :disabled="!page" @click="page--">上一页</button>{{ page+1 }} / {{ Math.ceil(rows.length/size) }}<button class="soft-btn" :disabled="(page+1)*size>=rows.length" @click="page++">下一页</button></div>
        </div>
        <div style="overflow:auto"><table><thead><tr><th>采集时间</th><th v-for="(n,i) in names" :key="n">{{ n }} {{ units[i] }}</th></tr></thead>
          <tbody><tr v-for="row in visible" :key="row.time"><td>{{ row.time.slice(5,16) }}</td><td v-for="(k,i) in columns" :key="k">{{ value(row[k],i) }}</td></tr></tbody>
        </table></div>
      </article>
    </template>
  </section>
</template>
<style>
.records{display:grid;grid-template-columns:minmax(0,1fr);gap:16px;font-variant-numeric:tabular-nums}
.records small,.records th{font-size:13px;font-weight:400;color:var(--text-secondary)}
.readings{display:grid;grid-template-columns:repeat(5,1fr);gap:16px}
.readings strong{display:block;font-size:clamp(20px,2vw,28px);margin-top:4px}
.ranges{display:flex;align-items:center;gap:8px;flex-wrap:wrap}
.records table{width:100%;border-spacing:0;font-size:14px;white-space:nowrap}
.records :is(td,th){text-align:right;padding:12px}
.records :is(td,th):first-child{text-align:left}
.records tbody tr:nth-child(odd){background:#06193666}
.records tbody tr:hover{background:#22539588}
@media(max-width:760px){.readings{grid-template-columns:repeat(2,1fr)}.records button{padding:9px}.ranges{gap:5px}}
</style>

<script setup lang="ts">
import { computed, onUnmounted, ref, shallowRef, watch } from 'vue';
import TrendChart from '../history/TrendChart.vue';
import { historyRange } from '../../services/historyApi';
import type { HistorySamplePoint, HistorySnapshot, RangeStatus } from '../../types/history';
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
function value(n:number|null,i:number) { return n == null ? '—' : n.toFixed(i===4?2:1); }
function time(ms:number) { return new Date(ms+28800000).toISOString().slice(0,19).replace('T',' '); }
const status = ref<RangeStatus>();
const snapshot = shallowRef<HistorySnapshot>();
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
const span = computed(() => (Date.parse(end.value)-Date.parse(start.value))/day+1);
const step = computed(() => span.value>7 ? 21600000 : span.value>1 ? 3600000 : 0);
// 设备使用北京时间，国外浏览器也应定位到同一个日志日。例如 choose(1) 只查昨天。
function choose(i:number, now=Date.now()) {
  preset.value = i;
  if (i===4) return;
  start.value = time(now-[0,1,6,29][i]*day).slice(0,10);
  end.value = time(now-(i===1?day:0)).slice(0,10);
}
choose(0);
let controller:AbortController | undefined;
let timer:number;
/** 例如 query(true) 保留同区间的完整快照；切换日期或来源必须取消旧请求并清除缓存。 */
async function query(refresh=false) {
  controller?.abort();
  clearTimeout(timer);
  const {signal} = controller = new AbortController();
  if (!refresh) {
    snapshot.value = status.value = undefined;
    rows.value = [];
    page.value = 0;
    error.value = '';
  }
  loading.value = !snapshot.value;
  try {
    const data = await historyRange(start.value,end.value,props.isMock,signal,snapshot.value,(recent,info)=>{
      if (signal.aborted || snapshot.value) return;
      rows.value = recent;
      status.value = info;
    });
    if (signal.aborted) return;
    // 重试期间展示的仍是旧快照，只有完整结果返回后才允许再次导出。
    error.value = '';
    snapshot.value = data;
    rows.value = data.rows;
    status.value = data.status;
    if (page.value*size >= data.rows.length) page.value = 0;
  } catch (e) {
    if (!signal.aborted) error.value = (snapshot.value ? '显示上次完整结果，' : '记录不完整，') + String(e);
  } finally {
    // 昨天也随北京时间午夜移动；自定义区间不跟随日历。
    if (!signal.aborted) {
      loading.value = false;
      const retry = !!error.value && span.value>=1 && span.value<=31;
      if (retry || preset.value!==4) {
        // 用同一个时刻校正区间并计算定时器；若请求跨日，由日期监听器发起全量查询。
        const now = Date.now(), queriedEnd = end.value;
        choose(preset.value,now);
        if (end.value!==queriedEnd) return;
        const midnight = day - (now+28800000)%day;
        const delay = retry ? 30000 : preset.value===1 ? day : (status.value?.intervalSec ?? 600)*1000;
        timer = window.setTimeout(() => {
          const previous = end.value;
          choose(preset.value);
          if (end.value===previous) void query(true);
        },preset.value===4 ? delay : Math.min(midnight,delay));
      }
    }
  }
}
watch([start,end,preset,()=>props.isMock],()=>void query(),{immediate:true});
onUnmounted(()=>{controller?.abort();clearTimeout(timer);});
/** 导出全部原始采样而不是当前页或分桶均值。仅输出时间和数值，缺测留空。 */
function download() {
  if (!snapshot.value || error.value) return;
  const csv = ['时间,'+names.map((n,i)=>n+'('+units[i]+')').join(','), ...snapshot.value.rows.map(r=>
    [time(r.time),...columns.map((k,i)=>r[k]==null?'':value(r[k],i))].join(','))];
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
      <button class="soft-btn" :disabled="!snapshot || !rows.length || !!error" @click="download">导出 CSV</button>
    </div>
    <div v-if="preset===4" class="ranges"><input class="soft-btn" type="date" aria-label="开始日期" v-model="start"> 至 <input class="soft-btn" type="date" aria-label="结束日期" v-model="end"></div>
    <div v-if="error" class="error-box">{{ error }} <button class="soft-btn" @click="query(true)">重试</button></div>
    <article v-else-if="loading || !rows.length" class="card">{{ loading?'正在加载记录…':'所选日期暂无记录' }}</article>
    <template v-if="rows.length">
      <template v-if="snapshot">
        <TrendChart v-for="(keys,i) in charts" :key="i" :rows="rows" :keys="keys" :title="['温度趋势','湿度趋势','气压趋势'][i]" :unit="units[i*2]" :step="step" :interval="snapshot.status.intervalSec*1000" />
      </template>
      <article class="card">
        <div class="card-head"><h2 class="card-title">历史明细 <small>{{ rows.length }} 条</small></h2>
          <div class="ranges"><button class="soft-btn" :disabled="!page" @click="page--">上一页</button>{{ page+1 }} / {{ Math.ceil(rows.length/size) }}<button class="soft-btn" :disabled="(page+1)*size>=rows.length" @click="page++">下一页</button></div>
        </div>
        <div style="overflow:auto"><table><thead><tr><th>采集时间</th><th v-for="(n,i) in names" :key="n">{{ n }} {{ units[i] }}</th></tr></thead>
          <tbody><tr v-for="row in visible" :key="row.key"><td>{{ time(row.time).slice(5) }}</td><td v-for="(k,i) in columns" :key="k">{{ value(row[k],i) }}</td></tr></tbody>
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

<script setup lang="ts">
import { ref, watch } from 'vue';
import type { AlarmConfig, AlarmItem, AlarmRuntime, BuzzerPattern } from '../../types/alarm';

const props = defineProps<{
  config: AlarmConfig | null;
  runtime: AlarmRuntime | null;
  busy: boolean;
  feedbackText: string;
  feedbackError: boolean;
}>();
const emit = defineEmits<{
  save: [cfg: AlarmConfig];
  'test-beep': [pattern: BuzzerPattern];
  'stop-beep': [];
}>();
const patterns = { boot_short: '短提示', hourly_chime: '整点声', alarm_double: '闹钟双响', long_single: '长单响' };
const repeats: Record<number,string> = { 0: '仅一次', 31: '工作日', 96: '周末', 127: '每天' };
const days = [...'一二三四五六日'];
const dialog = ref<HTMLDialogElement>();
const index = ref(-1);
const time = ref('');
const mask = ref(0);
const enabled = ref(true);
const deleting = ref(false);
const submitted = ref(false);
const hours = ['chimeStartHour','chimeEndHour'] as const;
const pad = (n: number) => String(n).padStart(2,'0');
const clock = (a: AlarmItem) => `${pad(a.hour)}:${pad(a.minute)}`;

/** edit() 新建；edit(i, true) 请求删除第 i 项。输入留在弹窗中，取消或网络失败不改变已保存的列表。 */
function edit(i = -1, remove = false) {
  const item = props.config?.alarms[i];
  index.value = i;
  time.value = item ? clock(item) : '07:30';
  mask.value = item?.daysMask ?? 0;
  enabled.value = item?.enabled ?? true;
  deleting.value = remove;
  submitted.value = false;
  dialog.value?.showModal();
}

/** 设备按整表替换，保留关闭的记录；例如 replace(i, null) 删除，replace(-1, item) 追加。 */
function replace(i: number, item: AlarmItem | null) {
  if (!props.config || props.busy) return;
  const alarms = props.config.alarms.slice();
  if (!item) alarms.splice(i,1);
  else if (i < 0) alarms.push(item);
  else alarms[i] = item;
  submitted.value = true;
  emit('save', { ...props.config, alarms });
}
function submit() {
  const [hour,minute] = time.value.split(':').map(Number);
  replace(index.value, deleting.value ? null : { hour, minute, daysMask: mask.value, enabled: enabled.value });
}
// 轮询也会替换配置。比如编辑 07:30 时设备刚响过，只同步开关，不清空时间和重复日草稿。
watch(() => props.config, (next, prev) => {
  const i = index.value;
  if (prev?.alarms[i]?.enabled && !next?.alarms[i]?.enabled) enabled.value = false;
  if (submitted.value && !props.feedbackError && !props.busy) {
    submitted.value = false;
    dialog.value?.close();
  }
});
</script>

<template>
  <section v-if="config" class="alarms">
    <article class="card list">
      <div class="card-head">
        <div><h2 class="card-title">我的闹钟 · {{ config.alarms.length }}/5</h2>
          <span class="muted">{{ runtime?.timeSynced ? '已校时' : '校时后才会响铃' }}</span>
        </div>
        <button class="primary-btn" :disabled="busy || config.alarms.length >= 5" @click="edit()">＋ 新增闹钟</button>
      </div>
      <div v-if="!config.alarms.length" class="empty muted">暂无闹钟，点击「新增闹钟」设置时间</div>
      <div v-for="(a,i) in config.alarms" :key="i" class="alarm-row">
        <div><strong>{{ clock(a) }}</strong><div class="muted">{{ repeats[a.daysMask] || '周' + days.filter((_,j) => a.daysMask & (1 << j)).join('、') }}</div></div>
        <button role="switch" :aria-label="clock(a) + ' 闹钟'" :aria-checked="a.enabled" :disabled="busy" @click="replace(i,{...a,enabled:!a.enabled})" />
        <button class="soft-btn" :disabled="busy" @click="edit(i)">编辑</button>
        <button class="soft-btn danger" :disabled="busy" @click="edit(i,true)">删除</button>
      </div>
      <span role="status" :class="feedbackError ? 'danger' : 'muted'">{{ feedbackText }}</span>
    </article>
    <article class="card">
      <label class="card-head card-title">整点报时<button role="switch" aria-label="整点报时" :aria-checked="config.chimeEnabled" :disabled="busy" @click="emit('save',{...config,chimeEnabled:!config.chimeEnabled})" /></label>
      <span class="muted">含起止整点，支持跨午夜</span>
      <label v-for="(key,i) in hours" :key="key" class="card-head">{{ i ? '结束' : '开始' }}时间
        <select :value="config[key]" :disabled="busy" @change="emit('save',{...config,[key]:Number(($event.target as HTMLSelectElement).value)})">
          <option v-for="h in 24" :key="h" :value="h-1">{{ pad(h-1) }}:00</option>
        </select>
      </label>
    </article>
    <article class="card">
      <div class="card-head"><h2 class="card-title">蜂鸣器试响</h2><button class="soft-btn" :disabled="busy" @click="emit('stop-beep')">立即停音</button></div>
      <div class="metrics"><button v-for="(label,p) in patterns" :key="p" class="soft-btn" :disabled="busy" @click="emit('test-beep',p)">{{ label }}</button></div>
    </article>
    <dialog ref="dialog" aria-labelledby="alarm-title">
      <form class="card" @submit.prevent="submit">
        <h2 id="alarm-title" class="card-title">{{ deleting ? `删除 ${time} 的闹钟？` : index < 0 ? '新增闹钟' : '编辑闹钟' }}</h2>
        <template v-if="!deleting">
          <input v-model="time" aria-label="响铃时间" type="time" required />
          <label class="card-head">启用闹钟<input v-model="enabled" type="checkbox" role="switch" /></label>
          <div class="choices"><button v-for="(label,n) in repeats" :key="n" type="button" :aria-pressed="mask === +n" @click="mask = +n">{{ label }}</button></div>
          <div class="choices"><button v-for="(d,i) in days" :key="d" :aria-label="'周'+d" type="button" :aria-pressed="!!(mask & (1 << i))" @click="mask ^= 1 << i">{{ d }}</button></div>
        </template>
        <span v-if="submitted && feedbackError" role="alert" class="danger">{{ feedbackText }}</span>
        <div class="metrics"><button type="button" class="soft-btn" @click="dialog?.close()">取消</button><button class="primary-btn" :disabled="busy">{{ deleting ? '确认删除' : '保存' }}</button></div>
      </form>
    </dialog>
  </section>
  <p v-else class="error-box">暂未读取到闹钟配置，请刷新重试。</p>
</template>

<style scoped>
.alarms {display:grid;grid-template-columns:minmax(0,1.6fr) minmax(285px,1fr);gap:16px;align-content:start}
.list {grid-row:span 2}
.empty {margin:auto;text-align:center;padding:48px 0}
.alarm-row,.choices {display:flex;align-items:center;gap:6px}
.alarm-row {padding:12px;background:var(--bg-canvas);border-radius:14px;flex-wrap:wrap}
.alarm-row>div {flex:1}
.alarm-row button {padding:9px}
strong,input[type=time] {font-size:28px;font-weight:600}
.danger {color:#ffaea7}
dialog {padding:0;border:0;border-radius:16px;background:#10264a;color:inherit;width:min(390px,94vw)}
dialog::backdrop {background:#02091caa;backdrop-filter:blur(5px)}
.choices button,select,input {border:0;border-radius:9px;padding:9px;background:var(--bg-canvas);color:inherit;cursor:pointer}
.choices button {flex:1;padding:10px 2px}
/* 按钮只随保存响应改变，避免取消 checkbox 默认行为后浏览器回滚选中态。 */
.alarms [role=switch] {appearance:none;border:none;cursor:pointer;width:42px;padding:3px;background:#465f84;border-radius:22px;margin:0}
.choices [aria-pressed=true],.alarms [role=switch]:is(:checked,[aria-checked=true]) {background:#226be0}
[role=switch]::before {content:'';display:block;background:white;width:18px;height:18px;border-radius:50%;transition:transform .15s}
:is(input:checked,[aria-checked=true])::before {transform:translateX(18px)}
@media(max-width:800px){.alarms {grid-template-columns:100%}}
</style>

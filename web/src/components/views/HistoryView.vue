<script setup lang="ts">
/**
 * 功能：「历史」页，集 TF 受控写入自检门禁、旧 CSV 只读预览/下载、
 *       轻量原生 SVG 趋势曲线与原始行核对于一体；纯留白分层，无装饰性横线。
 */
import { computed, onMounted, ref } from 'vue';
import TrendChart from '../history/TrendChart.vue';
import {
  buildHistoryDownloadUrl,
  loadHistoryFiles,
  loadHistoryRam,
  loadHistoryStatus,
  readHistoryCsv,
  runHistoryProbe,
  updateHistoryConfig,
} from '../../services/historyApi';
import type {
  HistoryFileItem,
  HistorySamplePoint,
  HistoryStatus,
  ParsedHistoryCsv,
} from '../../types/history';
import { parseHistoryCsv } from '../../utils/csvParser';

const props = defineProps<{
  isMock: boolean;
}>();

const emit = defineEmits<{
  'status-changed': [];
}>();

const status = ref<HistoryStatus | null>(null);
const files = ref<HistoryFileItem[]>([]);
const selectedSource = ref('__ram__');
const beginDate = ref('');
const endDate = ref('');
const ramRows = ref<HistorySamplePoint[]>([]);
const parsedCsv = ref<ParsedHistoryCsv | null>(null);
const csvTruncated = ref(false);
const csvTotalBytes = ref(0);
const viewMode = ref<'parsed' | 'raw'>('parsed');
const loading = ref(false);
const busy = ref(false);
const notice = ref('');
const noticeError = ref(false);

const INTERVAL_OPTIONS = [
  { value: 60, label: '1 分钟' },
  { value: 300, label: '5 分钟' },
  { value: 600, label: '10 分钟' },
  { value: 1800, label: '30 分钟' },
  { value: 3600, label: '60 分钟' },
];

function setNotice(text: string, isErr = false) {
  notice.value = text;
  noticeError.value = isErr;
}

function formatBytes(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

function formatDateParam(raw: string): string {
  return raw.replaceAll('-', '');
}

const activeRows = computed<HistorySamplePoint[]>(() => {
  if (selectedSource.value === '__ram__') {
    const begin = formatDateParam(beginDate.value);
    const end = formatDateParam(endDate.value);
    return ramRows.value.filter((r) => {
      const day = r.time.slice(0, 10).replaceAll('-', '');
      return (!begin || day >= begin) && (!end || day <= end);
    });
  }
  return parsedCsv.value?.rows ?? [];
});

const labels = computed(() => activeRows.value.map((r) => r.time));
const tempSeries = computed(() => [
  { name: '室内', color: '#ff997e', values: activeRows.value.map((r) => r.indoorC) },
  { name: '室外', color: '#58afff', values: activeRows.value.map((r) => r.outdoorC) },
]);
const humSeries = computed(() => [
  { name: '室外湿度', color: '#0f9d8a', values: activeRows.value.map((r) => r.outdoorHum) },
]);
const presSeries = computed(() => [
  { name: '气压', color: '#7c5ce0', values: activeRows.value.map((r) => r.pressureKpa) },
]);

const recentTableRows = computed(() => activeRows.value.slice(-24).reverse());

const formatLabelMap: Record<string, string> = {
  v2: '新版 clock_v2',
  legacy_t: '原厂 t.csv',
  legacy_w: '原厂 w.csv',
  header_matched: '表头自动识别',
  heuristic: '智能推测列',
  unrecognized: '未能识别列',
};

const gateBadge = computed(() => {
  if (!status.value || !status.value.tfMounted) return { text: '未插 TF 卡', cls: 'warn' };
  if (status.value.writeFaulted) return { text: '故障锁定只读', cls: 'warn' };
  if (status.value.writeEnabled && status.value.probeOk) return { text: '受控写入已开', cls: 'ok' };
  if (status.value.probeOk) return { text: '已自检 · 只读', cls: 'ok' };
  return { text: '只读保护中', cls: 'neutral' };
});

const logRatioPct = computed(() => {
  if (!status.value || status.value.maxFileBytes <= 0) return 0;
  return Math.min(100, Math.round((status.value.currentLogBytes / status.value.maxFileBytes) * 100));
});

const selectedFileItem = computed(() => files.value.find((f) => f.path === selectedSource.value) ?? null);

async function refreshMeta() {
  const [st, fl] = await Promise.all([
    loadHistoryStatus(props.isMock),
    loadHistoryFiles(props.isMock),
  ]);
  status.value = st;
  files.value = fl.files;
}

async function loadSelectedData() {
  loading.value = true;
  setNotice('');
  try {
    if (selectedSource.value === '__ram__') {
      ramRows.value = await loadHistoryRam(props.isMock);
      parsedCsv.value = null;
      csvTruncated.value = false;
      csvTotalBytes.value = 0;
      viewMode.value = 'parsed';
    } else {
      const begin = formatDateParam(beginDate.value);
      const end = formatDateParam(endDate.value);
      if (begin && end && begin > end) {
        setNotice('开始日期不能晚于结束日期', true);
        return;
      }
      const res = await readHistoryCsv(selectedSource.value, begin, end, props.isMock);
      csvTruncated.value = res.truncated;
      csvTotalBytes.value = res.totalBytes;
      parsedCsv.value = parseHistoryCsv(res.text, selectedSource.value);
      if (parsedCsv.value.format === 'unrecognized') {
        viewMode.value = 'raw';
      }
    }
  } catch (err) {
    setNotice(err instanceof Error ? err.message : '加载历史数据失败', true);
  } finally {
    loading.value = false;
  }
}

async function handleRefreshAll() {
  loading.value = true;
  try {
    await refreshMeta();
    await loadSelectedData();
  } catch (err) {
    setNotice(err instanceof Error ? err.message : '刷新历史状态失败', true);
  } finally {
    loading.value = false;
  }
}

async function handleRunProbe() {
  busy.value = true;
  setNotice('正在执行 /clock_v2/_write_probe.tmp 写读回校验…');
  try {
    status.value = await runHistoryProbe(props.isMock);
    setNotice('写入安全自检通过，现在可按需开启受控写入');
    emit('status-changed');
  } catch (err) {
    setNotice(err instanceof Error ? err.message : '写入自检失败，已保持只读锁定', true);
    try {
      await refreshMeta();
    } catch {
      // 保留原始失败原因
    }
  } finally {
    busy.value = false;
  }
}

async function handleToggleWrite(event: Event) {
  const checked = (event.target as HTMLInputElement).checked;
  busy.value = true;
  setNotice('');
  try {
    status.value = await updateHistoryConfig({ writeEnabled: checked }, props.isMock);
    setNotice(checked ? '已开启 /clock_v2/ 受控追加写入' : '已关闭写入，TF 卡回到只读保护');
    emit('status-changed');
  } catch (err) {
    setNotice(err instanceof Error ? err.message : '切换写入状态失败', true);
    await refreshMeta().catch(() => undefined);
  } finally {
    busy.value = false;
  }
}

async function handleIntervalChange(event: Event) {
  const val = Number((event.target as HTMLSelectElement).value);
  busy.value = true;
  try {
    status.value = await updateHistoryConfig({ intervalSec: val }, props.isMock);
    setNotice(`采样间隔已设为 ${Math.round(val / 60)} 分钟`);
  } catch (err) {
    setNotice(err instanceof Error ? err.message : '更新采样间隔失败', true);
  } finally {
    busy.value = false;
  }
}

onMounted(handleRefreshAll);
</script>

<template>
  <section class="history-stack">
    <div v-if="notice" :class="['notice-pill', { err: noticeError }]">{{ notice }}</div>

    <!-- 卡片 1：TF 受控写入门禁与自检 -->
    <article class="card">
      <div class="card-head">
        <div>
          <h2 class="card-title">TF 写入控制与安全自检</h2>
          <p class="muted">旧文件（含 2025v.csv）保持只读，新日志仅写入 /clock_v2/ 目录</p>
        </div>
        <span :class="['badge', gateBadge.cls]">{{ gateBadge.text }}</span>
      </div>

      <div v-if="status" class="control-grid">
        <div class="field-box">
          <span class="field-label">允许写入 TF 卡</span>
          <label class="switch-row">
            <input
              type="checkbox"
              :checked="status.writeEnabled"
              :disabled="busy || !status.tfMounted || !status.probeOk || status.writeFaulted"
              @change="handleToggleWrite"
            />
            <span>{{ status.writeEnabled ? '写入已开启' : '只读锁定' }}</span>
          </label>
          <span class="muted">
            {{ status.probeOk ? (status.probeMsg || '自检已通过') : '须先通过安全自检才允许开启' }}
          </span>
        </div>

        <div class="field-box">
          <span class="field-label">采样间隔</span>
          <select
            class="field-select"
            :value="status.intervalSec"
            :disabled="busy"
            @change="handleIntervalChange"
          >
            <option v-for="opt in INTERVAL_OPTIONS" :key="opt.value" :value="opt.value">
              {{ opt.label }}
            </option>
          </select>
          <span class="muted">本次开机内存已记录 {{ status.ramCount }} / 144 条</span>
        </div>
      </div>

      <div v-if="status" class="bar-wrap">
        <div class="bar-meta">
          <span>当月日志：{{ status.currentLogPath }}</span>
          <span>{{ formatBytes(status.currentLogBytes) }} / 1 MB</span>
        </div>
        <div class="bar-track">
          <div class="bar-fill" :style="{ width: `${logRatioPct}%` }" />
        </div>
        <p v-if="status.lastWriteError" class="err-text">最近提示：{{ status.lastWriteError }}</p>
      </div>

      <div class="btn-row">
        <button
          type="button"
          class="primary-btn"
          :disabled="busy || !status?.tfMounted"
          @click="handleRunProbe"
        >
          {{ busy ? '执行中…' : '运行写入安全自检' }}
        </button>
        <button type="button" class="soft-btn" :disabled="loading" @click="handleRefreshAll">
          刷新状态与文件
        </button>
      </div>
    </article>

    <!-- 卡片 2：数据源与日期筛选 -->
    <article class="card">
      <div class="card-head">
        <div>
          <h2 class="card-title">历史数据源</h2>
          <p class="muted">大文件预览自动读取首行表头与末尾 64 KB（最多 200 条）</p>
        </div>
        <span v-if="parsedCsv" class="badge neutral">
          {{ formatLabelMap[parsedCsv.format] || parsedCsv.format }}
        </span>
      </div>

      <div class="filter-grid">
        <label class="field-box">
          <span class="field-label">数据来源</span>
          <select v-model="selectedSource" class="field-select" @change="loadSelectedData">
            <option value="__ram__">本次开机内存记录（{{ ramRows.length }} 条）</option>
            <option v-for="f in files" :key="f.path" :value="f.path">
              {{ f.source === 'v2' ? '[新日志]' : '[只读旧文件]' }} {{ f.name }}（{{ formatBytes(f.sizeBytes) }}）
            </option>
          </select>
        </label>

        <label class="field-box">
          <span class="field-label">开始日期</span>
          <input v-model="beginDate" type="date" class="field-select" @change="loadSelectedData" />
        </label>

        <label class="field-box">
          <span class="field-label">结束日期</span>
          <input v-model="endDate" type="date" class="field-select" @change="loadSelectedData" />
        </label>
      </div>

      <div class="btn-row">
        <button type="button" class="soft-btn" :disabled="loading" @click="loadSelectedData">
          {{ loading ? '读取中…' : '查询曲线' }}
        </button>
        <a
          v-if="selectedFileItem && !isMock"
          class="soft-btn link-btn"
          :href="buildHistoryDownloadUrl(selectedFileItem.path)"
          download
        >
          下载原 CSV
        </a>
        <span v-else-if="selectedFileItem && isMock" class="muted">模拟模式暂不下载真实文件</span>
      </div>

      <div v-if="csvTruncated" class="hint-pill">
        原文件共 {{ formatBytes(csvTotalBytes) }}，当前仅展示末尾窗口最近 {{ activeRows.length }} 条，完整数据请点「下载原 CSV」。
      </div>
      <div v-if="parsedCsv?.warnings.length" class="hint-pill">
        <div v-for="w in parsedCsv.warnings" :key="w">{{ w }}</div>
        <button v-if="parsedCsv.guessed" type="button" class="inline-link" @click="viewMode = 'raw'">
          核对原始前 10 行
        </button>
      </div>
    </article>

    <!-- 卡片 3：趋势曲线 -->
    <article class="card">
      <div class="card-head">
        <h2 class="card-title">环境趋势曲线</h2>
        <span class="badge neutral">{{ activeRows.length }} 点</span>
      </div>
      <div class="charts-stack">
        <TrendChart
          title="室内 / 室外温度"
          unit="°C"
          :labels="labels"
          :series="tempSeries"
          empty-text="暂无温度采样点"
        />
        <TrendChart
          title="室外湿度（天气源）"
          unit="%"
          :labels="labels"
          :series="humSeries"
          empty-text="当前无室外湿度数据"
        />
        <TrendChart
          title="室内气压"
          unit="kPa"
          :labels="labels"
          :series="presSeries"
          empty-text="暂无气压采样点"
        />
      </div>
    </article>

    <!-- 卡片 4：明细表 / 原始前 10 行 -->
    <article class="card">
      <div class="card-head">
        <h2 class="card-title">数据明细</h2>
        <div v-if="parsedCsv" class="seg">
          <button
            type="button"
            :class="['seg-btn', { active: viewMode === 'parsed' }]"
            @click="viewMode = 'parsed'"
          >
            解析明细
          </button>
          <button
            type="button"
            :class="['seg-btn', { active: viewMode === 'raw' }]"
            @click="viewMode = 'raw'"
          >
            原始前 10 行
          </button>
        </div>
      </div>

      <div v-if="viewMode === 'raw' && parsedCsv" class="raw-box">
        <pre v-if="parsedCsv.rawPreviewLines.length">{{ parsedCsv.rawPreviewLines.join('\n') }}</pre>
        <p v-else class="muted">没有可显示的原始文本。</p>
      </div>
      <div v-else class="table-wrap">
        <div v-if="recentTableRows.length === 0" class="muted">当前条件下暂无采样记录。</div>
        <table v-else class="hist-table">
          <thead>
            <tr>
              <th>时间</th>
              <th>室内 °C</th>
              <th>室外 °C</th>
              <th>湿度 %</th>
              <th>气压 kPa</th>
            </tr>
          </thead>
          <tbody>
            <tr v-for="r in recentTableRows" :key="r.time">
              <td class="mono">{{ r.time.slice(5, 16) }}</td>
              <td>{{ r.indoorC !== null ? r.indoorC.toFixed(1) : '--' }}</td>
              <td>{{ r.outdoorC !== null ? r.outdoorC.toFixed(1) : '--' }}</td>
              <td>{{ r.outdoorHum !== null ? Math.round(r.outdoorHum) : '--' }}</td>
              <td>{{ r.pressureKpa !== null ? r.pressureKpa.toFixed(2) : '--' }}</td>
            </tr>
          </tbody>
        </table>
      </div>
    </article>
  </section>
</template>

<style scoped>
.history-stack {
  display: flex;
  flex-direction: column;
  gap: 16px;
}

.notice-pill {
  padding: 11px 14px;
  border-radius: var(--radius-md);
  background: var(--ok-bg);
  color: var(--ok-text);
  font-size: 13px;
  font-weight: 600;
}

.notice-pill.err {
  background: var(--warn-bg);
  color: var(--warn-text);
}

.control-grid,
.filter-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(190px, 1fr));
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

.field-select {
  border: none;
  border-radius: 10px;
  padding: 8px 10px;
  background: var(--bg-card);
  color: var(--text-primary);
  font-size: 13px;
}

.switch-row {
  display: inline-flex;
  align-items: center;
  gap: 8px;
  font-size: 14px;
  font-weight: 600;
}

.bar-wrap {
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.bar-meta {
  display: flex;
  flex-wrap: wrap;
  justify-content: space-between;
  gap: 8px;
  font-size: 12px;
  color: var(--text-secondary);
}

.bar-track {
  height: 8px;
  border-radius: 999px;
  background: var(--bg-canvas);
  overflow: hidden;
}

.bar-fill {
  height: 100%;
  border-radius: 999px;
  background: var(--accent);
  transition: width 0.25s ease;
}

.err-text {
  margin: 0;
  font-size: 12px;
  color: var(--warn-text);
}

.btn-row {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 10px;
}

.link-btn {
  text-decoration: none;
  display: inline-flex;
  align-items: center;
}

.hint-pill {
  background: var(--accent-soft);
  color: var(--text-primary);
  border-radius: 12px;
  padding: 10px 12px;
  font-size: 12px;
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.inline-link {
  align-self: flex-start;
  border: none;
  background: transparent;
  color: var(--accent);
  font-size: 12px;
  font-weight: 700;
  padding: 0;
  cursor: pointer;
}

.charts-stack {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(min(100%, 360px), 1fr));
  gap: 16px;
}
.charts-stack > :first-child {grid-column:1/-1}
@media (min-width: 960px) {
  .history-stack {display:grid;grid-template-columns:repeat(2,minmax(0,1fr))}
  .notice-pill,.history-stack article:nth-of-type(n+3) {grid-column:1/-1}
}

.seg {
  display: inline-flex;
  background: var(--bg-canvas);
  border-radius: 999px;
  padding: 3px;
  gap: 2px;
}

.seg-btn {
  border: none;
  background: transparent;
  color: var(--text-secondary);
  font-size: 12px;
  font-weight: 600;
  padding: 5px 10px;
  border-radius: 999px;
  cursor: pointer;
}

.seg-btn.active {
  background: var(--bg-card);
  color: var(--accent);
  box-shadow: 0 1px 4px rgba(15, 23, 42, 0.08);
}

.raw-box {
  background: var(--bg-canvas);
  border-radius: var(--radius-md);
  padding: 12px;
  overflow-x: auto;
}

.raw-box pre {
  margin: 0;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12px;
  white-space: pre-wrap;
  word-break: break-all;
}

.table-wrap {
  overflow-x: auto;
}

.hist-table {
  width: 100%;
  border-collapse: separate;
  border-spacing: 0 6px;
  font-size: 12px;
}

.hist-table th {
  text-align: left;
  font-weight: 600;
  color: var(--text-secondary);
  padding: 4px 8px;
  white-space: nowrap;
}

.hist-table tbody tr {
  background: var(--bg-canvas);
}

.hist-table td {
  padding: 8px;
  white-space: nowrap;
}

.hist-table td:first-child {
  border-radius: 10px 0 0 10px;
}

.hist-table td:last-child {
  border-radius: 0 10px 10px 0;
}

.mono {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}
</style>

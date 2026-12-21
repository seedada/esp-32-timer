<script setup lang="ts">
/**
 * 功能：「联网」管理页，提供无密码开放热点扫码触发、Wi-Fi 扫描配网、三源天气切换及根证书管理。
 * 设计约束：纯白圆角卡片 + 留白分层，无装饰性横线；接口不回传 Wi-Fi 密码与高德 Key 原文。
 */
import { computed, ref, watch } from 'vue';
import { copyTextSafe, normalizeCityQuery, searchCities } from '../../services/citySearch';
import {
  CITY_PRESETS,
  WIFI_LIMIT,
  type WifiRequest,
  type CitySearchResult,
  type NetworkStatus,
  type WeatherConfigResponse,
  type WeatherUpdate,
  type WeatherProvider,
  type WifiScanItem,
} from '../../types/network';

const props = defineProps<{
  // 两个入口共用组件，切换时不丢失尚未提交的城市和网络草稿。
  weatherTab: boolean;
  network: NetworkStatus | null;
  weather: WeatherConfigResponse | null;
  busy: boolean;
  scanResults: WifiScanItem[];
  scanning: boolean;
  feedbackText: string;
  feedbackError: boolean;
}>();

const emit = defineEmits<{
  scan: [];
  'update-wifi': [payload: WifiRequest];
  'toggle-qr': [showQr: boolean];
  'save-weather': [payload: WeatherUpdate];
  refresh: [];
  'save-ca': [pem: string | null];
}>();

const ssidInput = ref('');
const passwordInput = ref('');
const providerDraft = ref<WeatherProvider>('openmeteo');
const cityDraft = ref('北京');
const latDraft = ref(39.9042);
const lonDraft = ref(116.4074);
const resolvedCityName = ref('北京');
const coordsManuallyEdited = ref(false);
const coordsExpanded = ref(false);
const citySearching = ref(false);
const cityResults = ref<CitySearchResult[]>([]);
const cityHint = ref('');
const cityHintError = ref(false);
const amapKeyInput = ref('');
const mojiUrlDraft = ref('');
const clearMojiUrl = ref(false);

watch(providerDraft, () => {
  // 切走后再保存其他天气源，不能提交隐藏的地址或删除意图。
  mojiUrlDraft.value = '';
  clearMojiUrl.value = false;
});
const copiedTarget = ref('');
const caOpen = ref(false);
const caInput = ref('');

const MOJI_PREFIX = 'https://tianqi.moji.com/weather/china/';
const MOJI_EXAMPLE = 'https://tianqi.moji.com/weather/china/guangxi/liuzhou';
const QUICK_CITIES = ['北京', '上海', '广州', '深圳', '杭州', '成都', '武汉', '柳州'];

watch(
  () => props.network?.ssid,
  (val, previous) => {
    if (!ssidInput.value || ssidInput.value === previous) ssidInput.value = val ?? '';
  },
  { immediate: true },
);

watch(
  () => props.weather?.config,
  (cfg) => {
    if (!cfg) return;
    providerDraft.value = cfg.provider;
    cityDraft.value = cfg.cityName;
    resolvedCityName.value = cfg.cityName;
    latDraft.value = cfg.latitude;
    lonDraft.value = cfg.longitude;
    coordsManuallyEdited.value = false;
    // 轮询只更新配置状态，不用设备数据回填正在编辑的私人地址。
  },
  { immediate: true },
);

const updatedLabel = computed(() => {
  const epoch = props.weather?.state.updatedEpoch ?? 0;
  if (!epoch) return '尚未更新';
  const d = new Date(epoch * 1000);
  return `${String(d.getHours()).padStart(2, '0')}:${String(d.getMinutes()).padStart(2, '0')}:${String(d.getSeconds()).padStart(2, '0')}`;
});

const cityNeedsResolve = computed(() => {
  const typed = normalizeCityQuery(cityDraft.value);
  const resolved = normalizeCityQuery(resolvedCityName.value);
  return Boolean(typed) && typed !== resolved;
});

function formatCoord(value: unknown): string {
  const num = Number(value);
  return value !== '' && Number.isFinite(num) ? num.toFixed(4) : '--';
}

function onManualCoordInput() {
  coordsManuallyEdited.value = true;
}

function applyCity(name: string, lat: number, lon: number, note = '') {
  cityDraft.value = name;
  resolvedCityName.value = name;
  latDraft.value = Number(lat.toFixed(4));
  lonDraft.value = Number(lon.toFixed(4));
  coordsManuallyEdited.value = false;
  cityResults.value = [];
  cityHintError.value = false;
  cityHint.value = note || `已匹配：${name}（${formatCoord(latDraft.value)}, ${formatCoord(lonDraft.value)}）`;
}

function pickCity(name: string) {
  const found = CITY_PRESETS.find((c) => c.name === name);
  if (!found) return;
  applyCity(found.name, found.lat, found.lon);
}

async function lookupCity(): Promise<boolean> {
  const query = normalizeCityQuery(cityDraft.value);
  if (!query) {
    cityHintError.value = true;
    cityHint.value = '请先输入城市名，例如：柳州';
    return false;
  }
  citySearching.value = true;
  cityHint.value = '';
  cityHintError.value = false;
  try {
    const preferOffline = Boolean(props.network && !props.network.connected);
    const { results, offlineFallback } = await searchCities(query, preferOffline);
    if (results.length === 0) {
      cityResults.value = [];
      cityHintError.value = true;
      cityHint.value = offlineFallback
        ? '当前未连外网且内置表未收录该城市；可展开“手动经纬度”填写'
        : '未找到匹配城市，请尝试简化名称或展开“手动经纬度”填写';
      return false;
    }
    if (results.length === 1) {
      const only = results[0];
      applyCity(
        only.name,
        only.lat,
        only.lon,
        `已定位：${only.name}（${only.detail}）`,
      );
      return true;
    }
    cityResults.value = results;
    cityHint.value = offlineFallback
      ? '离线匹配到以下城市，请点选：'
      : '请点选匹配的城市：';
    return true;
  } finally {
    citySearching.value = false;
  }
}

async function copyHint(text: string, key: string) {
  const ok = await copyTextSafe(text);
  copiedTarget.value = ok ? key : 'fail';
  window.setTimeout(() => {
    if (copiedTarget.value === key || copiedTarget.value === 'fail') {
      copiedTarget.value = '';
    }
  }, 1800);
}

// 例如从家庭网络改选访客网络时，不能把刚输入的家庭密码提交给另一个 SSID。
watch(ssidInput, () => { passwordInput.value = ''; });
const savedWifi = computed(() => {
  const net = props.network;
  const ssid = ssidInput.value.trim();
  if (net?.savedNetworks) return net.savedNetworks.find((item) => item.ssid === ssid);
  return net?.ssid === ssid ? net : undefined;
});
const wifiFull = computed(() => !savedWifi.value && (props.network?.savedNetworks?.length ?? 0) >= WIFI_LIMIT);

function forgetWifi(ssid: string) {
  if (!window.confirm(`删除「${ssid}」及其凭据？删除当前网络可能导致网页断开。`)) return;
  if (ssidInput.value === ssid) ssidInput.value = '';
  emit('update-wifi', { action: 'forget', ssid });
}

function submitWifi() {
  const ssid = ssidInput.value.trim();
  if (!ssid || wifiFull.value) return;
  emit('update-wifi', {
    ssid,
    password: passwordInput.value,
    keepExistingPassword: !passwordInput.value && Boolean(savedWifi.value?.hasPassword),
  });
  passwordInput.value = '';
}

async function submitWeather() {
  let finalCity = cityDraft.value.trim() || '本地';
  let finalLat = Number(latDraft.value);
  let finalLon = Number(lonDraft.value);

  // 仅在用户未手改经纬度时才自动查找新城市坐标，避免覆盖手工填写的值
  if (
    (providerDraft.value === 'openmeteo' || providerDraft.value === 'amap') &&
    cityNeedsResolve.value &&
    !coordsManuallyEdited.value
  ) {
    const preferOffline = Boolean(props.network && !props.network.connected);
    const { results } = await searchCities(finalCity, preferOffline);
    if (results.length > 0) {
      const exact = results.find((r) => normalizeCityQuery(r.name) === normalizeCityQuery(finalCity));
      const picked = exact ?? results[0];
      finalCity = picked.name;
      finalLat = picked.lat;
      finalLon = picked.lon;
      applyCity(picked.name, picked.lat, picked.lon, `保存前已自动定位：${picked.name}（${picked.detail}）`);
    } else {
      cityHintError.value = true;
      cityHint.value = '未能自动匹配该城市坐标，请展开“手动经纬度”填写后再保存';
      coordsExpanded.value = true;
      return;
    }
  }

  if (
    (providerDraft.value === 'openmeteo' || providerDraft.value === 'amap') &&
    (latDraft.value === ('' as unknown as number) ||
      lonDraft.value === ('' as unknown as number) ||
      !Number.isFinite(finalLat) ||
      !Number.isFinite(finalLon))
  ) {
    cityHintError.value = true;
    cityHint.value = '纬度或经度无效，请重新查找城市或填写有效数值';
    coordsExpanded.value = true;
    return;
  }

  emit('save-weather', {
    provider: providerDraft.value,
    cityName: finalCity,
    latitude: finalLat,
    longitude: finalLon,
    amapKey: amapKeyInput.value.trim() || undefined,
    mojiUrl: clearMojiUrl.value ? undefined : mojiUrlDraft.value.trim() || undefined,
    clearMojiUrl: clearMojiUrl.value || undefined,
  });
  mojiUrlDraft.value = '';
  clearMojiUrl.value = false;
  amapKeyInput.value = '';
}
</script>

<template>
  <section class="net-grid">
    <!-- Wi-Fi 配网与开放热点二维码 -->
    <article v-if="!weatherTab" class="card">
      <div class="card-head">
        <div>
          <h2 class="card-title">Wi-Fi 与扫码配网</h2>
          <p class="muted">
            {{ network?.connected ? `已连接 ${network.ssid} · ${network.ip}` : '未连接家庭 Wi-Fi' }}
          </p>
        </div>
        <span :class="['badge', network?.connected ? 'ok' : 'warn']">
          {{ network?.connected ? `${network.rssi} dBm` : '待配网' }}
        </span>
      </div>

      <div class="metrics">
        <div class="metric">
          <span class="metric-label">NTP 北京时间</span>
          <span class="metric-value">{{ network?.timeSynced ? (network.localTime || '已校时') : '等待校时' }}</span>
        </div>
        <div class="metric">
          <span class="metric-label">开放配网热点</span>
          <span class="metric-value">{{ network?.apActive ? network.apSsid : '已自动关闭' }}</span>
        </div>
      </div>

      <div class="action-row">
        <button
          type="button"
          class="soft-btn"
          :disabled="busy"
          @click="emit('toggle-qr', !network?.showingQr)"
        >
          {{ network?.showingQr ? '隐藏屏幕二维码' : '在屏幕显示配网二维码' }}
        </button>
        <button type="button" class="soft-btn" :disabled="busy || scanning" @click="emit('scan')">
          {{ scanning ? '正在扫描…' : '扫描附近 Wi-Fi' }}
        </button>
      </div>

      <div v-if="network?.savedNetworks" class="saved-list">
        <span class="field-label">已保存 {{ network.savedNetworks.length }}/{{ WIFI_LIMIT }}{{ wifiFull ? ' · 添加前请先删除一个网络' : '' }}</span>
        <div v-for="item in network.savedNetworks" :key="item.ssid" class="saved-row">
          <button type="button" class="scan-chip" @click="ssidInput = item.ssid">
            {{ item.ssid }}{{ item.hasPassword ? ' 🔒' : ' · 开放' }}
          </button>
          <span v-if="network.connected && network.ssid === item.ssid" class="badge ok">已连接</span>
          <button v-else type="button" class="soft-btn" :disabled="busy || scanning"
            @click="emit('update-wifi', { action: 'connect', ssid: item.ssid })">连接</button>
          <button type="button" class="soft-btn" :disabled="busy || scanning" @click="forgetWifi(item.ssid)">删除</button>
        </div>
      </div>

      <div v-if="scanResults.length" class="scan-list">
        <button
          v-for="item in scanResults"
          :key="item.ssid"
          type="button"
          class="scan-chip"
          @click="ssidInput = item.ssid"
        >
          <span>{{ item.ssid }}</span>
          <span class="muted">{{ item.rssi }}dBm {{ item.secured ? '🔒' : '开放' }}</span>
        </button>
      </div>

      <div class="form-grid">
        <label class="field-box">
          <span class="field-label">家庭 Wi-Fi 名称（SSID）</span>
          <input v-model="ssidInput" type="text" class="text-input" placeholder="输入或点击上方扫描结果" maxlength="32" />
        </label>
        <label class="field-box">
          <span class="field-label">Wi-Fi 密码（留空可保持已保存密码）</span>
          <input
            v-model="passwordInput"
            type="password"
            class="text-input"
            :placeholder="savedWifi?.hasPassword ? '已保存（不回传原文）' : '无密码可留空'"
            maxlength="63"
          />
        </label>
      </div>

      <div class="right-actions">
        <button type="button" class="primary-btn" :disabled="busy || scanning || wifiFull || !ssidInput.trim()" @click="submitWifi">
          保存并连接 Wi-Fi
        </button>
      </div>
    </article>

    <!-- 多源天气设置 -->
    <article v-else class="card">
      <div class="card-head">
        <div>
          <h2 class="card-title">多源天气服务</h2>
          <p class="muted">
            上次更新：{{ updatedLabel }}
            <template v-if="weather?.state.valid"> · {{ weather.state.description }} {{ Math.round(weather.state.tempC) }}°</template>
          </p>
        </div>
        <span :class="['badge', weather?.state.valid ? 'ok' : 'neutral']">
          {{ weather?.state.loading ? '同步中' : weather?.state.valid ? '正常' : '待获取' }}
        </span>
      </div>

      <p v-if="weather?.state.lastError" class="error-box">{{ weather.state.lastError }}</p>

      <div class="segmented wide" role="group" aria-label="选择天气数据源">
        <button
          type="button"
          :class="['seg-btn', { active: providerDraft === 'openmeteo' }]"
          @click="providerDraft = 'openmeteo'"
        >
          Open-Meteo（默认）
        </button>
        <button
          type="button"
          :class="['seg-btn', { active: providerDraft === 'amap' }]"
          @click="providerDraft = 'amap'"
        >
          高德（可选Key）
        </button>
        <button
          type="button"
          :class="['seg-btn', { active: providerDraft === 'moji' }]"
          @click="providerDraft = 'moji'"
        >
          墨迹（流式）
        </button>
      </div>

      <p v-if="providerDraft === 'openmeteo'" class="muted">
        Open-Meteo 为免 Key 海外接口，国内网络同步可能较慢（约 3–6 秒）；追求秒级刷新可切到「墨迹（流式）」或填入免费 Key 用「高德」。
      </p>

      <div v-if="providerDraft === 'openmeteo' || providerDraft === 'amap'" class="form-stack">
        <div class="field-box">
          <span class="field-label">城市名称（直接输入任意城市，保存时自动匹配位置）</span>
          <div class="city-input-row">
            <input
              v-model="cityDraft"
              type="text"
              class="text-input"
              placeholder="例如：柳州、桂林、三亚、苏州"
              maxlength="20"
              @keyup.enter="lookupCity"
            />
            <button
              type="button"
              class="soft-btn compact-btn"
              :disabled="busy || citySearching"
              @click="lookupCity"
            >
              {{ citySearching ? '查找中…' : '查找城市' }}
            </button>
          </div>
        </div>

        <p v-if="cityHint" :class="['city-hint', { error: cityHintError }]">{{ cityHint }}</p>
        <p v-else-if="coordsManuallyEdited" class="city-hint">
          当前使用手动经纬度（{{ formatCoord(latDraft) }}, {{ formatCoord(lonDraft) }}）
        </p>
        <p v-else-if="cityNeedsResolve" class="city-hint">
          城市名已改为「{{ cityDraft.trim() }}」，点「查找城市」或直接保存时会自动更新位置坐标。
        </p>
        <p v-else class="city-hint">
          当前已定位：{{ resolvedCityName }}（{{ formatCoord(latDraft) }}, {{ formatCoord(lonDraft) }}）
        </p>

        <div v-if="cityResults.length" class="scan-list">
          <button
            v-for="item in cityResults"
            :key="`${item.name}-${item.lat}-${item.lon}`"
            type="button"
            class="scan-chip"
            @click="applyCity(item.name, item.lat, item.lon, `已选择：${item.name}（${item.detail}）`)"
          >
            <span>{{ item.name }}</span>
            <span class="muted">{{ item.detail }}</span>
          </button>
        </div>

        <div class="quick-city-row">
          <span class="field-label">常用：</span>
          <button
            v-for="name in QUICK_CITIES"
            :key="name"
            type="button"
            :class="['city-chip', { active: resolvedCityName === name && !cityNeedsResolve }]"
            @click="pickCity(name)"
          >
            {{ name }}
          </button>
          <button type="button" class="link-btn" @click="coordsExpanded = !coordsExpanded">
            {{ coordsExpanded ? '收起经纬度' : '手动经纬度' }}
          </button>
        </div>

        <div v-if="coordsExpanded" class="coord-pair">
          <label class="field-box">
            <span class="field-label">纬度</span>
            <input v-model.number="latDraft" type="number" step="0.0001" class="text-input" @input="onManualCoordInput" />
          </label>
          <label class="field-box">
            <span class="field-label">经度</span>
            <input v-model.number="lonDraft" type="number" step="0.0001" class="text-input" @input="onManualCoordInput" />
          </label>
        </div>
      </div>

      <div v-if="providerDraft === 'amap'" class="field-box">
        <span class="field-label">
          高德 Web 服务免费 Key
          <template v-if="weather?.config.hasAmapKey">（已保存 {{ weather.config.amapKeyMask }}）</template>
        </span>
        <input v-model="amapKeyInput" type="password" class="text-input" placeholder="留空保持原有 Key" />
      </div>

      <template v-if="providerDraft === 'moji'">
        <div class="field-box">
          <span class="field-label">墨迹天气城市页地址（流式低内存解析）</span>
          <input
            v-model="mojiUrlDraft"
            type="password"
            autocomplete="new-password"
            :disabled="clearMojiUrl"
            class="text-input"
            :placeholder="weather?.config.hasMojiUrl ? '已保存，留空保留原地址' : '粘贴城市页 https:// 地址'"
          />
          <label v-if="weather?.config.hasMojiUrl" class="muted">
            <input v-model="clearMojiUrl" type="checkbox" /> 保存时清除已存地址
          </label>
        </div>

        <div class="hint-panel">
          <p class="hint-title">地址格式与示例（可直接选中或点右侧复制）</p>
          <div class="copy-row">
            <code class="copy-code">{{ MOJI_PREFIX }}</code>
            <button type="button" class="copy-btn" @click="copyHint(MOJI_PREFIX, 'prefix')">
              {{ copiedTarget === 'prefix' ? '已复制' : '复制前缀' }}
            </button>
          </div>
          <div class="copy-row">
            <code class="copy-code">{{ MOJI_EXAMPLE }}</code>
            <button type="button" class="copy-btn" @click="copyHint(MOJI_EXAMPLE, 'example')">
              {{ copiedTarget === 'example' ? '已复制' : '复制示例' }}
            </button>
          </div>
          <p class="muted">
            仅允许官方前缀开头的地址；请将示例末尾换成你的「省份/城市」拼音。若对方改版会提示失败而不填充假数据。
          </p>
        </div>
      </template>

      <div class="action-row spread">
        <button type="button" class="soft-btn" :disabled="busy" @click="emit('refresh')">立即刷新天气</button>
        <button type="button" class="primary-btn" :disabled="busy" @click="submitWeather">保存天气设置</button>
      </div>
    </article>

    <!-- HTTPS 根证书防护（默认折叠保持清爽） -->
    <article v-if="weatherTab" class="card">
      <div class="card-head">
        <div>
          <h2 class="card-title">HTTPS 根证书保护</h2>
          <p class="muted">
            已内置 {{ weather?.config.builtinRootCaCount ?? 5 }} 张长期根证书（有效期至 2029–2040），自动免疫叶证书 90 天续期。
          </p>
        </div>
        <button type="button" class="soft-btn" @click="caOpen = !caOpen">
          {{ caOpen ? '收起' : '管理' }}
        </button>
      </div>

      <div v-if="caOpen" class="ca-body">
        <p class="muted">
          当前状态：{{ weather?.config.hasCustomCa ? '已配置自定义根 CA（失败时仍会用内置根严格复验）' : '使用内置长期根证书（推荐）' }}。
          仅在服务商未来更换全新根机构时才需上传公开 PEM（≤ 3800 字节，拒绝私钥）。
        </p>
        <textarea
          v-model="caInput"
          rows="4"
          class="ca-textarea"
          placeholder="-----BEGIN CERTIFICATE-----&#10;...&#10;-----END CERTIFICATE-----"
        />
        <div class="right-actions">
          <button
            v-if="weather?.config.hasCustomCa"
            type="button"
            class="soft-btn"
            :disabled="busy"
            @click="emit('save-ca', null)"
          >
            恢复内置根证书
          </button>
          <button
            type="button"
            class="primary-btn"
            :disabled="busy || !caInput.trim()"
            @click="emit('save-ca', caInput.trim()); caInput = ''"
          >
            校验并保存根 CA
          </button>
        </div>
      </div>
    </article>

    <p v-if="feedbackText" :class="['feedback-banner', 'full-span', { error: feedbackError }]">
      {{ feedbackText }}
    </p>
  </section>
</template>

<style scoped>
.net-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(min(100%, 380px), 1fr));
  align-items: start;
  gap: 18px;
}

.full-span {
  grid-column: 1 / -1;
}

.action-row {
  display: flex;
  flex-wrap: wrap;
  gap: 8px;
}

.action-row.spread {
  justify-content: space-between;
}

.right-actions {
  display: flex;
  justify-content: flex-end;
  gap: 8px;
}

.saved-list,
.saved-row {
  display: grid;
  align-items: center;
  gap: 8px;
}

.saved-row {
  grid-template-columns: minmax(0, 1fr) auto auto;
}

.saved-row .scan-chip {
  justify-self: start;
  max-width: 100%;
  overflow-wrap: anywhere;
}

.scan-list {
  display: flex;
  flex-wrap: wrap;
  gap: 8px;
}

.scan-chip {
  border: none;
  border-radius: 12px;
  padding: 8px 12px;
  background: var(--bg-canvas);
  color: var(--text-primary);
  display: inline-flex;
  align-items: center;
  gap: 8px;
  font-size: 13px;
  font-weight: 600;
  cursor: pointer;
}

@media(min-width:768px) {
  .net-grid .form-grid {display:grid;grid-template-columns:repeat(2,minmax(0,1fr))}
  .saved-row {padding:10px;background:var(--bg-canvas);border-radius:12px}
}
.form-stack,
.form-grid {
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.coord-pair {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 10px;
}

.city-input-row {
  display: flex;
  align-items: center;
  gap: 8px;
}

.compact-btn {
  flex-shrink: 0;
  padding: 7px 12px;
  font-size: 13px;
}

.city-hint {
  margin: 0;
  font-size: 12px;
  color: var(--text-secondary);
}

.city-hint.error {
  color: var(--warn-text);
  font-weight: 600;
}

.quick-city-row {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 6px;
}

.city-chip {
  border: none;
  border-radius: 999px;
  padding: 5px 10px;
  background: var(--bg-canvas);
  color: var(--text-secondary);
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.city-chip.active {
  background: var(--accent-soft, rgba(29, 110, 242, 0.12));
  color: var(--accent);
}

.link-btn {
  border: none;
  background: transparent;
  color: var(--accent);
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
  padding: 4px 4px;
  margin-left: auto;
  white-space: nowrap;
}

.hint-panel {
  display: flex;
  flex-direction: column;
  gap: 8px;
  padding: 12px;
  border-radius: var(--radius-md);
  background: var(--bg-canvas);
  user-select: text;
}

.hint-title {
  margin: 0;
  font-size: 12px;
  font-weight: 600;
  color: var(--text-secondary);
}

.copy-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  padding: 8px 10px;
  border-radius: 10px;
  background: var(--bg-card);
}

.copy-code {
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12px;
  color: var(--text-primary);
  word-break: break-all;
  user-select: text;
}

.copy-btn {
  flex-shrink: 0;
  border: none;
  border-radius: 8px;
  padding: 5px 10px;
  background: var(--bg-canvas);
  color: var(--accent);
  font-size: 12px;
  font-weight: 600;
  cursor: pointer;
}

.field-box {
  background: var(--bg-canvas);
  border-radius: var(--radius-md);
  padding: 10px 12px;
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.field-label {
  font-size: 12px;
  font-weight: 600;
  color: var(--text-secondary);
}

.text-input,
.ca-textarea {
  border: none;
  background: transparent;
  color: var(--text-primary);
  font-size: 14px;
  font-family: inherit;
  outline: none;
  width: 100%;
}

.ca-textarea {
  background: var(--bg-canvas);
  border-radius: var(--radius-md);
  padding: 12px;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 12px;
  resize: vertical;
}

.ca-body {
  display: flex;
  flex-direction: column;
  gap: 12px;
}

.segmented {
  display: grid;
  grid-template-columns: repeat(3, 1fr);
  padding: 4px;
  border-radius: 999px;
  background: var(--bg-canvas);
  gap: 4px;
}

.seg-btn {
  border: none;
  border-radius: 999px;
  padding: 8px 8px;
  font-size: 12px;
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

.feedback-banner {
  margin: 0;
  padding: 12px 16px;
  border-radius: var(--radius-md);
  background: var(--ok-bg);
  color: var(--ok-text);
  font-size: 13px;
  font-weight: 600;
}

.feedback-banner.error {
  background: var(--warn-bg);
  color: var(--warn-text);
}
</style>

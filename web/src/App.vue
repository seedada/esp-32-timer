<script setup lang="ts">
/**
 * 功能：管理后台入口，协调设备状态、外观配置、扫码配网/NTP/天气服务与实时 480x320 预览。
 */
import { computed, onMounted, onUnmounted, ref, watch } from 'vue';
import NavBar from './components/layout/NavBar.vue';
import PreviewToolbar from './components/preview/PreviewToolbar.vue';
import AlarmBuzzerCard from './components/device/AlarmBuzzerCard.vue';
import AppearanceView from './components/views/AppearanceView.vue';
import DeviceView from './components/views/DeviceView.vue';
import HistoryView from './components/views/HistoryView.vue';
import NetworkWeatherView from './components/views/NetworkWeatherView.vue';
import OverviewView from './components/views/OverviewView.vue';
import {
  loadSystemInfo,
  loadUiConfig,
  saveUiConfig,
  sendUiPreview,
  shouldUseScenarioToolbar,
} from './services/deviceApi';
import {
  loadNetworkStatus,
  loadWeatherConfig,
  saveCustomCaPem,
  saveWeatherConfig,
  updateWifi,
  scanWifiNetworks,
  togglePortalQr,
  triggerWeatherRefresh,
} from './services/networkApi';
import {
  otaUploading,
  confirmOtaApp,
  loadOtaStatus,
  rollbackOtaApp,
  type OtaStatus,
} from './services/otaApi';
import {
  loadAlarmConfig,
  loadBuzzerStatus,
  saveAlarmConfig,
  stopBuzzer,
  testBuzzer,
} from './services/alarmApi';
import { DEFAULT_UI_CONFIG, DEMO_NETWORK, getWeatherPreset } from './services/mockData';
import type { AlarmConfig, AlarmRuntime, BuzzerPattern } from './types/alarm';
import { indoorSnapshot } from './utils/indoor';
import type { SystemInfo } from './types/device';
import type {
  NetworkStatus,
  WeatherConfigResponse,
  WeatherUpdate,
  WeatherProvider,
  WifiRequest,
  WifiScanItem,
} from './types/network';
import type {
  AdminTabId,
  AppearanceMode,
  ClockPreviewData,
  PreviewScenario,
  ThemeKind,
  UiConfig,
  UiRuntimeState,
} from './types/ui';
import { isScreenOffActive, resolveAppliedBrightness, resolveEffectiveTheme } from './utils/appearance';

const activeTab = ref<AdminTabId>('overview');
const systemInfo = ref<SystemInfo | null>(null);
const savedConfig = ref<UiConfig>({ ...DEFAULT_UI_CONFIG });
const draftConfig = ref<UiConfig>({ ...DEFAULT_UI_CONFIG });
const runtime = ref<UiRuntimeState | null>(null);
const networkStatus = ref<NetworkStatus | null>(null);
const weatherData = ref<WeatherConfigResponse | null>(null);
const otaStatus = ref<OtaStatus | null>(null);
const alarmConfig = ref<AlarmConfig | null>(null);
const alarmRuntime = ref<AlarmRuntime | null>(null);
const alarmBusy = ref(false);
const alarmFeedback = ref('');
const alarmFeedbackError = ref(false);
const scanResults = ref<WifiScanItem[]>([]);
const scanning = ref(false);
const isMock = ref(false);
const errorMessage = ref('');
const busy = ref(false);
const feedbackText = ref('');
const feedbackError = ref(false);
const showToolbar = shouldUseScenarioToolbar();

const scenario = ref<PreviewScenario>({
  enabled: showToolbar,
  timeSynced: true,
  minutes: 9 * 60 + 30,
  second: 18,
  weatherPreset: 'partly_cloudy',
  sensorOnline: true,
  tfMounted: true,
  wifiState: 'connected',
  showQrOverlay: false,
});

let tickTimer: number | null = null;
let weatherPollTimer: number | null = null;
let weatherPollLeft = 0;
let buzzerPollTimer: number | null = null;
const liveUptimeOffset = ref(0);
// 设备分钟按每秒计时独立推进，仅在新响应到达时校正，避免混入浏览器本地时区。
const deviceClockBaseMinutes = ref(0);
const deviceClockOffsetSec = ref(0);
const deviceClockSynced = ref(false);
let uiMutationSeq = 0;
// 单次超时可能只是设备繁忙，连续两次失败才把上次读数标为过期。
const missedPolls = ref(0);
const offline = computed(() => missedPolls.value >= 2);
const lastContact = ref('');
const appearanceLocked = computed(() => !systemInfo.value || offline.value || busy.value);

const isDirty = computed(
  () => JSON.stringify(draftConfig.value) !== JSON.stringify(savedConfig.value),
);

function applyRuntimeSnapshot(rt: UiRuntimeState | null | undefined) {
  if (!rt) return;
  runtime.value = { ...rt };
  deviceClockSynced.value = Boolean(rt.timeSynced);
  if (typeof rt.currentMinutes === 'number' && Number.isFinite(rt.currentMinutes)) {
    deviceClockBaseMinutes.value = Math.max(0, Math.min(1439, Math.floor(rt.currentMinutes)));
    deviceClockOffsetSec.value = 0;
  }
}

const deviceMinutes = computed(
  () => (deviceClockBaseMinutes.value + Math.floor(deviceClockOffsetSec.value / 60)) % 1440,
);

const effectiveTimeSynced = computed(() =>
  scenario.value.enabled ? scenario.value.timeSynced : deviceClockSynced.value,
);

const effectiveMinutes = computed(() => {
  if (scenario.value.enabled) return scenario.value.minutes;
  return deviceMinutes.value;
});

const activeConfigForPreview = computed(() =>
  activeTab.value === 'appearance' ? draftConfig.value : savedConfig.value,
);

const effectiveTheme = computed<ThemeKind>(() =>
  resolveEffectiveTheme(
    activeConfigForPreview.value,
    effectiveTimeSynced.value,
    effectiveMinutes.value,
    Boolean(runtime.value?.previewActive),
    runtime.value?.resolvedTheme ?? 'dark',
  ),
);

const effectiveScreenOff = computed(() =>
  isScreenOffActive(
    activeConfigForPreview.value,
    effectiveTimeSynced.value,
    effectiveMinutes.value,
    Boolean(runtime.value?.previewActive),
  ),
);

const appliedBrightness = computed(() =>
  resolveAppliedBrightness(
    activeConfigForPreview.value,
    effectiveTheme.value,
    Boolean(runtime.value?.previewActive),
    runtime.value?.previewActive ? runtime.value.appliedBrightness : null,
    effectiveScreenOff.value,
  ),
);

const previewData = computed<ClockPreviewData>(() => {
  const cfg = activeConfigForPreview.value;
  const minutes = effectiveMinutes.value;
  const info = systemInfo.value;
  const now = new Date();

  const wifiConnected = scenario.value.enabled
    ? scenario.value.wifiState === 'connected'
    : Boolean(networkStatus.value?.connected ?? info?.wifiConnected);
  const apMode = scenario.value.enabled
    ? scenario.value.wifiState === 'ap'
    : Boolean(networkStatus.value?.apActive ?? !wifiConnected);
  const sensorOnline = !scenario.value.enabled || scenario.value.sensorOnline;
  const tfMounted = scenario.value.enabled
    ? scenario.value.tfMounted
    : Boolean(info?.tfCard.mounted);
  const showQrOverlay = scenario.value.enabled
    ? scenario.value.showQrOverlay
    : Boolean(networkStatus.value?.showingQr);

  // 开发预览模式下使用调试条天气预设；连真机时直接渲染真实天气状态
  const useSimWeather = scenario.value.enabled;
  const preset = getWeatherPreset(useSimWeather ? scenario.value.weatherPreset : 'pending');
  const liveWs = weatherData.value?.state;
  const hasLiveWeather = !useSimWeather && Boolean(liveWs?.valid);

  const weatherValid = useSimWeather ? preset.valid : hasLiveWeather;
  const weatherIcon = useSimWeather ? preset.id : hasLiveWeather ? liveWs!.icon : 'pending';
  const outdoorTempC = useSimWeather
    ? preset.tempC
    : hasLiveWeather
      ? Math.round(liveWs!.tempC)
      : null;
  const weatherText = useSimWeather
    ? preset.text
    : hasLiveWeather
      ? liveWs!.description
      : liveWs?.lastError
        ? '等待天气'
        : '待获取天气';
  const weatherSubText = useSimWeather
    ? preset.subText
    : hasLiveWeather
      ? `${liveWs!.hasHumidity ? `${Math.round(liveWs!.humidityPct)}%` : ''}${liveWs!.hasHumidity && liveWs!.windText ? ' · ' : ''}${liveWs!.windText}`
      : wifiConnected
        ? '正在同步中'
        : '离线待联网';
  const forecast = useSimWeather
    ? preset.forecast
    : hasLiveWeather
      ? liveWs!.forecast
      : [];
  const cityLabel = !useSimWeather && liveWs?.cityName && wifiConnected
    ? `${liveWs.cityName} · 天气时钟`
    : wifiConnected
      ? '已联网 · 天气时钟'
      : '待配网 · 天气时钟';
  const ipText = scenario.value.enabled
    ? (wifiConnected ? DEMO_NETWORK.ip : '192.168.4.1')
    : (wifiConnected ? (networkStatus.value?.ip || info?.ipAddress || '') : (networkStatus.value?.apIp || '192.168.4.1'));
  const providerNames: Record<WeatherProvider, string> = {
    openmeteo: 'Open-Meteo',
    amap: '高德天气',
    tencent: '腾讯天气',
  };
  const weatherProviderLabel = !useSimWeather && liveWs
    ? providerNames[liveWs.provider]
    : undefined;

  return {
    theme: effectiveTheme.value,
    timeSynced: effectiveTimeSynced.value,
    hour: Math.floor(minutes / 60),
    minute: minutes % 60,
    second: scenario.value.enabled ? scenario.value.second : now.getSeconds(),
    month: now.getMonth() + 1,
    day: now.getDate(),
    weekday: now.getDay(),
    uptimeSeconds: (info?.uptimeSeconds ?? 0) + liveUptimeOffset.value,
    showSeconds: cfg.showSeconds,
    use24Hour: cfg.use24Hour,
    locationText: cityLabel,
    ipText,
    wifiConnected,
    apMode,
    tfMounted,
    showQrOverlay,
    apSsid: networkStatus.value?.apSsid || DEMO_NETWORK.apSsid,
    apIp: networkStatus.value?.apIp || '192.168.4.1',
    weatherValid,
    weatherProviderLabel,
    weatherError: !useSimWeather ? (liveWs?.lastError || '') : '',
    weatherLoading: !useSimWeather ? Boolean(liveWs?.loading) : false,
    weatherIcon,
    outdoorTempC,
    weatherText,
    weatherSubText,
    ...indoorSnapshot(info?.sensor, sensorOnline),
    forecast,
  };
});

function setFeedback(text: string, isErr = false) {
  feedbackText.value = text;
  feedbackError.value = isErr;
}

async function refreshUiState() {
  if (!systemInfo.value || busy.value || otaUploading || isMock.value) return;
  const seq = uiMutationSeq;
  const wasDirty = isDirty.value;
  try {
    const uiRes = await loadUiConfig();
    // 期间已有更新的保存或试看操作时丢弃迟到响应；替换前判断当前是否脏，避免外部变更把干净草稿误判为脏。
    if (seq !== uiMutationSeq || busy.value || otaUploading) return;
    const dirtyNow = isDirty.value;
    savedConfig.value = { ...uiRes.data.config };
    applyRuntimeSnapshot(uiRes.data.runtime);
    if (!wasDirty && !dirtyNow) {
      draftConfig.value = { ...uiRes.data.config };
    }
  } catch {
    // 周期校时失败保留现有快照
  }
}

async function handleSaveConfig() {
  if (appearanceLocked.value) return;
  const seq = ++uiMutationSeq;
  busy.value = true;
  setFeedback('');
  try {
    const res = await saveUiConfig({ ...draftConfig.value }, isMock.value);
    if (seq !== uiMutationSeq) return;
    savedConfig.value = { ...res.data.config };
    draftConfig.value = { ...res.data.config };
    applyRuntimeSnapshot(res.data.runtime);
    setFeedback(isMock.value ? '已更新模拟预览配置' : '已保存并同步到时钟屏幕');
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : '保存失败', true);
  } finally {
    busy.value = false;
  }
}

async function handleQuickMode(mode: AppearanceMode) {
  if (appearanceLocked.value) return;
  const wasDirty = isDirty.value;
  const seq = ++uiMutationSeq;
  busy.value = true;
  setFeedback('');
  try {
    const res = await saveUiConfig({ ...savedConfig.value, appearanceMode: mode }, isMock.value);
    if (seq !== uiMutationSeq) return;
    savedConfig.value = { ...res.data.config };
    applyRuntimeSnapshot(res.data.runtime);
    draftConfig.value = wasDirty
      ? { ...draftConfig.value, appearanceMode: res.data.config.appearanceMode }
      : { ...res.data.config };
    setFeedback(isMock.value ? '已更新模拟预览配置' : '已保存并同步到时钟屏幕');
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : '保存失败', true);
  } finally {
    busy.value = false;
  }
}

async function handleDevicePreview(theme: ThemeKind | null) {
  if (appearanceLocked.value) return;
  const seq = ++uiMutationSeq;
  busy.value = true;
  setFeedback('');
  try {
    // 试看须发送正常目标亮度而非息屏 0，确保时段内可临时点亮屏幕。
    const targetBrightness =
      theme === null
        ? null
        : resolveAppliedBrightness(activeConfigForPreview.value, theme, false, null, false);
    const res = await sendUiPreview(
      { theme, brightness: targetBrightness, durationSeconds: 30 },
      isMock.value,
    );
    if (seq !== uiMutationSeq) return;
    applyRuntimeSnapshot(res.data.runtime);
    setFeedback(
      theme === null
        ? '已退出临时预览'
        : `已在${isMock.value ? '模拟' : '真机'}屏幕临时预览${theme === 'light' ? '浅色' : '深色'}（30 秒后恢复）`,
    );
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : '预览请求失败', true);
  } finally {
    busy.value = false;
  }
}

function handleResetDraft() {
  draftConfig.value = { ...savedConfig.value };
  setFeedback('');
}

async function handleScanWifi() {
  scanning.value = true;
  setFeedback('');
  try {
    let res = await scanWifiNetworks(isMock.value);
    if (res.scanning) {
      await new Promise((r) => window.setTimeout(r, 2200));
      res = await scanWifiNetworks(isMock.value);
    }
    scanResults.value = res.networks;
    setFeedback(res.networks.length ? `扫描到 ${res.networks.length} 个网络` : '暂未扫描到可用网络');
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : '扫描失败', true);
  } finally {
    scanning.value = false;
  }
}

async function applyWifiRequest(payload: WifiRequest) {
  busy.value = true;
  setFeedback('');
  try {
    networkStatus.value = await updateWifi(payload, isMock.value);
    setFeedback('action' in payload && payload.action === 'forget'
      ? '已删除 Wi-Fi'
      : '已提交连接请求，请按设备显示的地址访问');
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : 'Wi-Fi 操作失败', true);
  } finally {
    busy.value = false;
  }
}

async function handleToggleQr(showQr: boolean) {
  busy.value = true;
  setFeedback('');
  try {
    networkStatus.value = await togglePortalQr(showQr, isMock.value, 60);
    setFeedback(showQr ? '已在屏幕展示配网二维码（60 秒后自动恢复）' : '已隐藏配网二维码');
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : '切换失败', true);
  } finally {
    busy.value = false;
  }
}

function stopWeatherPoll() {
  if (weatherPollTimer !== null) {
    window.clearTimeout(weatherPollTimer);
    weatherPollTimer = null;
  }
  weatherPollLeft = 0;
}

/** 触发保存/刷新后短轮询设备天气状态，避免页面一直停在异步请求前的旧结果。 */
function startWeatherPoll(prevEpoch: number, prevError: string) {
  stopWeatherPoll();
  if (isMock.value) return;
  weatherPollLeft = 15;
  let seenLoading = false;
  const runStep = async () => {
    // 固件逐片确认期间不排队请求天气，结束后继续原轮询次数。
    if (otaUploading || offline.value || document.hidden) {
      weatherPollTimer = window.setTimeout(runStep, 1200);
      return;
    }
    weatherPollLeft -= 1;
    try {
      const latest = await loadWeatherConfig();
      weatherData.value = latest;
      const st = latest.state;
      if (st.loading) {
        seenLoading = true;
      }
      if (!st.loading && st.updatedEpoch > prevEpoch) {
        setFeedback(`已同步${st.cityName ? `「${st.cityName}」` : ''}天气：${st.description} ${Math.round(st.tempC)}°`);
        stopWeatherPoll();
        return;
      }
      if (!st.loading && st.lastError && (st.lastError !== prevError || seenLoading)) {
        setFeedback(st.lastError, true);
        stopWeatherPoll();
        return;
      }
    } catch {
      // 网络瞬断时继续按剩余次数重试
    }
    if (weatherPollLeft > 0) {
      weatherPollTimer = window.setTimeout(runStep, 1200);
    } else {
      const latestErr = weatherData.value?.state.lastError;
      setFeedback(latestErr || '后台仍在同步，请稍后查看最新状态', Boolean(latestErr));
      stopWeatherPoll();
    }
  };
  weatherPollTimer = window.setTimeout(runStep, 900);
}

async function handleSaveWeather(payload: WeatherUpdate, saved: () => void) {
  busy.value = true;
  setFeedback('');
  const prevEpoch = weatherData.value?.state.updatedEpoch ?? 0;
  const prevError = weatherData.value?.state.lastError ?? '';
  try {
    weatherData.value = await saveWeatherConfig(payload, isMock.value);
    saved();
    setFeedback(isMock.value ? '已更新模拟天气设置' : '天气设置已保存，正在同步最新数据…');
    startWeatherPoll(prevEpoch, prevError);
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : '保存天气设置失败', true);
  } finally {
    busy.value = false;
  }
}

async function handleRefreshWeather() {
  busy.value = true;
  setFeedback('');
  const prevEpoch = weatherData.value?.state.updatedEpoch ?? 0;
  const prevError = weatherData.value?.state.lastError ?? '';
  try {
    weatherData.value = await triggerWeatherRefresh(isMock.value);
    setFeedback(isMock.value ? '已刷新模拟天气' : '正在向天气源请求最新数据…');
    startWeatherPoll(prevEpoch, prevError);
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : '刷新失败', true);
  } finally {
    busy.value = false;
  }
}

async function handleSaveCa(pem: string | null) {
  busy.value = true;
  setFeedback('');
  const prevEpoch = weatherData.value?.state.updatedEpoch ?? 0;
  const prevError = weatherData.value?.state.lastError ?? '';
  try {
    weatherData.value = await saveCustomCaPem(pem, isMock.value);
    setFeedback(pem ? '自定义根 CA 已校验并保存，正在重验天气…' : '已恢复使用内置长期根证书');
    startWeatherPoll(prevEpoch, prevError);
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : '证书校验失败', true);
  } finally {
    busy.value = false;
  }
}

async function refreshOtaOnly() {
  try {
    otaStatus.value = await loadOtaStatus(isMock.value);
  } catch {
    // OTA 状态刷新失败不阻断设备页浏览
  }
}

async function handleConfirmOta() {
  try {
    otaStatus.value = await confirmOtaApp(isMock.value);
    setFeedback('已确认保留当前固件版本');
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : '确认固件失败', true);
  }
}

async function handleRollbackOta() {
  try {
    otaStatus.value = await rollbackOtaApp(isMock.value);
    setFeedback(isMock.value ? '已模拟触发回滚重启' : '已切换备用槽位，设备即将重启…');
    if (!isMock.value) window.setTimeout(() => window.location.reload(), 9000);
  } catch (err) {
    setFeedback(err instanceof Error ? err.message : '回滚失败', true);
  }
}

function stopBuzzerPoll() {
  if (buzzerPollTimer !== null) {
    window.clearTimeout(buzzerPollTimer);
    buzzerPollTimer = null;
  }
}

/** 仅在蜂鸣器发声期间短轮询，待机时不产生后台流量。 */
function startBuzzerPoll() {
  stopBuzzerPoll();
  const step = async () => {
    if (otaUploading) {
      buzzerPollTimer = window.setTimeout(step, 1000);
      return;
    }
    try {
      const bs = await loadBuzzerStatus(isMock.value);
      if (alarmRuntime.value) {
        alarmRuntime.value = {
          ...alarmRuntime.value,
          ringing: bs.active,
          reason: bs.reason,
          pattern: bs.pattern,
        };
      }
      if (bs.active) {
        buzzerPollTimer = window.setTimeout(step, 1000);
        return;
      }
    } catch {
      // 单次网络抖动后停止轮询，避免无意义重试
    }
    stopBuzzerPoll();
  };
  buzzerPollTimer = window.setTimeout(step, 1000);
}

const ringBannerText = computed(() => {
  const reason = alarmRuntime.value?.reason;
  if (reason === 'alarm') return '闹钟响铃中';
  if (reason === 'chime') return '整点报时响铃中';
  return '蜂鸣器试响中';
});

let readingAlarm = false;
/** 响铃可能短于轮询间隔，直接读取设备配置，不靠蜂鸣器推断。无参数，例如切回前台时 refreshAlarm()。 */
async function refreshAlarm() {
  if (!systemInfo.value || readingAlarm || alarmBusy.value || otaUploading || document.hidden) return;
  const previous = alarmConfig.value;
  readingAlarm = true;
  const res = await loadAlarmConfig(isMock.value).catch(() => null);
  readingAlarm = false;
  // 保存会替换配置引用，迟到的旧请求不能撤销刚保存的更改。
  if (!res || alarmBusy.value || previous !== alarmConfig.value || otaUploading) return;
  alarmConfig.value = res.config;
  alarmRuntime.value = res.runtime;
  if (res.runtime.ringing && buzzerPollTimer === null) startBuzzerPoll();
}
watch(activeTab, tab => { if (tab === 'alarm') void refreshAlarm(); });

async function handleSaveAlarm(nextCfg: AlarmConfig) {
  if (alarmBusy.value) return;
  alarmBusy.value = true;
  alarmFeedback.value = '';
  alarmFeedbackError.value = false;
  try {
    // 报时只提交报时字段。列表改动前核对设备快照，不能按旧索引覆盖已触发的记录。
    const { alarms, ...chime } = nextCfg;
    const current = alarmConfig.value?.alarms;
    if (alarms !== current) {
      const latest = await loadAlarmConfig(isMock.value);
      if (JSON.stringify(latest.config.alarms) !== JSON.stringify(current)) {
        alarmConfig.value = latest.config;
        alarmRuntime.value = latest.runtime;
        throw Error('闹钟状态已变化，请核对后重试');
      }
    }
    const res = await saveAlarmConfig(alarms === current ? chime : { alarms }, isMock.value);
    alarmConfig.value = res.config;
    alarmRuntime.value = res.runtime;
    alarmFeedback.value = isMock.value ? '已保存（模拟预览）' : '已保存到设备';
  } catch (err) {
    alarmFeedback.value = err instanceof Error ? err.message : '保存失败';
    alarmFeedbackError.value = true;
  } finally {
    alarmBusy.value = false;
  }
}

async function handleTestBeep(pattern: BuzzerPattern) {
  alarmBusy.value = true;
  alarmFeedback.value = '';
  alarmFeedbackError.value = false;
  try {
    const bs = await testBuzzer(pattern, isMock.value);
    if (alarmRuntime.value) {
      alarmRuntime.value = {
        ...alarmRuntime.value,
        ringing: bs.active,
        reason: bs.reason,
        pattern: bs.pattern,
      };
    }
    alarmFeedback.value = isMock.value ? '已触发模拟试响' : '已发送试响指令';
    if (bs.active) startBuzzerPoll();
  } catch (err) {
    alarmFeedback.value = err instanceof Error ? err.message : '试响失败';
    alarmFeedbackError.value = true;
  } finally {
    alarmBusy.value = false;
  }
}

async function handleStopBeep() {
  stopBuzzerPoll();
  alarmBusy.value = true;
  try {
    const bs = await stopBuzzer(isMock.value);
    if (alarmRuntime.value) {
      alarmRuntime.value = {
        ...alarmRuntime.value,
        ringing: bs.active,
        reason: bs.reason,
        pattern: bs.pattern,
      };
    }
    alarmFeedback.value = '已停止响铃';
    alarmFeedbackError.value = false;
  } catch (err) {
    alarmFeedback.value = err instanceof Error ? err.message : '停音失败';
    alarmFeedbackError.value = true;
  } finally {
    alarmBusy.value = false;
  }
}

let readingSystem = false;
// 轮询与历史页共用请求，避免慢响应覆盖较新的采样。无参数，例如 void refreshSystemInfoOnly()。
async function refreshSystemInfoOnly() {
  if (readingSystem || otaUploading) return;
  readingSystem = true;
  try {
    // 首次必须一起取得设备配置和状态；连接恢复后只刷新状态，避免覆盖正在编辑的草稿。
    if (!systemInfo.value) {
      await loadDashboard();
    } else {
      systemInfo.value = (await loadSystemInfo()).data;
      if (!offline.value && (!networkStatus.value || !weatherData.value)) await loadMissingSettings();
    }
    const recovered = offline.value;
    missedPolls.value = 0;
    liveUptimeOffset.value = 0;
    lastContact.value = new Date().toLocaleString();
    errorMessage.value = '';
    // 重连后只更新设备快照，不再执行初始化填表。保存或天气轮询已更新的数据优先。
    if (recovered && !otaUploading) {
      await loadMissingSettings(true);
      if (otaUploading) return;
      void refreshAlarm();
      void refreshOtaOnly();
    }
  } catch (err) {
    if (!systemInfo.value) {
      errorMessage.value = err instanceof Error ? err.message : '无法加载设备状态';
    } else if (!otaUploading && !document.hidden) {
      missedPolls.value++;
    }
  } finally {
    readingSystem = false;
  }
}

// 无参数。仅在首次加载或初始化失败后调用，例如 await loadDashboard()。
async function loadDashboard() {
  // 先确认设备可达，避免一次断线留下三项无效的排队请求。
  const infoRes = await loadSystemInfo();
  const uiRes = await loadUiConfig();
  savedConfig.value = { ...uiRes.data.config };
  draftConfig.value = { ...uiRes.data.config };
  applyRuntimeSnapshot(uiRes.data.runtime);
  isMock.value = infoRes.isMock || uiRes.isMock;
  systemInfo.value = infoRes.data;
  await loadMissingSettings();
  if (!otaUploading) await refreshOtaOnly();
  await refreshAlarm();
}

const networkError = ref('');
const weatherError = ref('');
const settingsMessage = computed(() => {
  const error = activeTab.value === 'network' && !networkStatus.value ? networkError.value
    : activeTab.value === 'weather' && !weatherData.value ? weatherError.value : null;
  return error === null ? '' : error ? `${error}，正在自动重试…` : '正在读取设备配置…';
});

// 仅整机重连时调用 loadMissingSettings(true) 刷新已有快照。普通轮询只补缺项，迟到的响应不能覆盖保存结果。
async function loadMissingSettings(reconnected = false) {
  const net = networkStatus.value, weather = weatherData.value;
  if ((!net || reconnected) && !otaUploading) {
    try {
      const data = await loadNetworkStatus();
      if (!busy.value && net === networkStatus.value) {
        networkStatus.value = data;
        // 网络状态已校时但外观运行态仍未校时，立即补读一次以取得真实分钟，避免停留在 00:00。
        if (data.timeSynced && !deviceClockSynced.value) void refreshUiState();
      }
      networkError.value = '';
    } catch (err) {
      networkError.value = err instanceof Error ? err.message : '网络状态读取失败';
    }
  }
  if (otaUploading || weatherPollLeft) return;
  if (!weather || reconnected) {
    try {
      const data = await loadWeatherConfig();
      if (!busy.value && weather === weatherData.value && !weatherPollLeft) weatherData.value = data;
      weatherError.value = '';
    } catch (err) {
      weatherError.value = err instanceof Error ? err.message : '天气配置读取失败';
    }
  }
  // 网络可能比天气晚一轮恢复，即使本轮没请求天气也要检查已有快照。
  const state = weatherData.value?.state;
  if (!weatherPollLeft && networkStatus.value?.connected && state && (state.loading || !state.valid)) {
    startWeatherPoll(state.updatedEpoch, state.lastError);
  }
}

onMounted(async () => {
  document.addEventListener('visibilitychange', refreshAlarm);
  await refreshSystemInfoOnly();
  // 重连计时不能依赖已冻结的运行时间。初始化失败时不受当前标签页限制。
  let seconds = 0;
  tickTimer = window.setInterval(() => {
    if (systemInfo.value && !offline.value) {
      liveUptimeOffset.value += 1;
      if (deviceClockSynced.value) {
        deviceClockOffsetSec.value += 1;
      }
    }
    if (otaUploading) return;
    if (++seconds % 3 === 0 && !document.hidden && !busy.value && !scanning.value) {
      const waiting = readingSystem || !systemInfo.value || missedPolls.value > 0;
      if (!isMock.value) void refreshSystemInfoOnly();
      if (!waiting && !isMock.value && seconds % 60 === 0) {
        void refreshUiState();
      }
      // 历史页常驻时只读设备天气缓存，不触发上游刷新，也不与保存后的轮询竞争。
      if (!waiting && activeTab.value === 'history' && !isMock.value && seconds % 60 === 0 && !weatherPollLeft) {
        void loadWeatherConfig().then(data => { if (activeTab.value === 'history') weatherData.value = data; })
          .catch(() => { /* 短暂掉线保留上次读数，历史页按天气时间戳判断过期。 */ });
      }
      if (!waiting && (activeTab.value === 'alarm' || alarmConfig.value?.alarms.some(a => a.enabled && !a.daysMask))) {
        void refreshAlarm();
      }
    }
    if (scenario.value.enabled) {
      scenario.value.second = (scenario.value.second + 1) % 60;
    }
    if (runtime.value?.previewActive && runtime.value.previewRemainingSeconds > 0) {
      runtime.value.previewRemainingSeconds -= 1;
      if (runtime.value.previewRemainingSeconds === 0) {
        runtime.value.previewActive = false;
      }
    }
    if (otaStatus.value?.pendingVerify && otaStatus.value.confirmRemainingSec > 0) {
      otaStatus.value.confirmRemainingSec -= 1;
      if (otaStatus.value.confirmRemainingSec === 0) {
        refreshOtaOnly();
      }
    }
  }, 1000);
});

onUnmounted(() => {
  document.removeEventListener('visibilitychange', refreshAlarm);
  if (tickTimer !== null) window.clearInterval(tickTimer);
  stopWeatherPoll();
  stopBuzzerPoll();
});
</script>

<template>
  <main class="shell">
    <header class="topbar">
      <div class="title-group">
        <h1>天气时钟管理后台</h1>
      </div>
      <div class="header-right">
        <span v-if="isMock" class="badge warn">电脑模拟预览</span>
        <span v-else-if="offline" class="badge warn">设备离线</span>
        <span v-else-if="systemInfo" class="badge ok">已连接设备</span>
      </div>
    </header>

    <!-- 上传中切页会卸载进度卡片，并启动历史页的轮询。 -->
    <NavBar :model-value="activeTab" @update:model-value="tab => { if (!otaUploading) activeTab = tab }" />

    <!-- 右栏独立排列，避免导航高度把第一条提示撑成整屏。 -->
    <div class="workspace">
    <div v-if="alarmRuntime?.ringing" class="ota-banner">
      <span>{{ ringBannerText }}</span>
      <div class="ota-banner-actions">
        <button type="button" class="soft-btn" @click="handleStopBeep">停止响铃</button>
      </div>
    </div>

    <div v-if="otaStatus?.pendingVerify" class="ota-banner">
      <span>新固件试运行中（{{ otaStatus.confirmRemainingSec }} 秒后自动确认保留）</span>
      <div class="ota-banner-actions">
        <button type="button" class="soft-btn" @click="handleConfirmOta">立即确认</button>
        <button v-if="otaStatus.canRollBack" type="button" class="soft-btn" @click="handleRollbackOta">立即回滚</button>
      </div>
    </div>

    <div v-if="offline" role="status" class="error-box">设备暂未响应，正在重连… 上次更新：{{ lastContact }}</div>
    <div v-if="!systemInfo" role="status" class="error-box">
      {{ errorMessage ? `${errorMessage}，正在重试…` : '正在读取设备配置…' }}
    </div>

    <OverviewView
      v-else-if="activeTab === 'overview'"
      :preview-data="previewData"
      :system-info="systemInfo"
      :config="savedConfig"
      :runtime="runtime"
      :applied-brightness="appliedBrightness"
      :screen-off="effectiveScreenOff"
      :busy="appearanceLocked"
      :offline="offline"
      :demo="isMock"
      @quick-mode="handleQuickMode"
      @preview-device="handleDevicePreview"
      @goto-appearance="activeTab = 'appearance'"
    />

    <AppearanceView
      v-else-if="activeTab === 'appearance'"
      v-model:draft="draftConfig"
      :dirty="isDirty"
      :busy="busy"
      :offline="offline"
      :preview-data="previewData"
      :runtime="runtime"
      :applied-brightness="appliedBrightness"
      :screen-off="effectiveScreenOff"
      :feedback-text="feedbackText"
      :feedback-error="feedbackError"
      @save="handleSaveConfig"
      @reset="handleResetDraft"
      @preview-device="handleDevicePreview"
    />

    <div v-else-if="settingsMessage" role="status" class="error-box">
      {{ settingsMessage }}
    </div>
    <NetworkWeatherView
      v-else-if="activeTab === 'network' || activeTab === 'weather'"
      :weather-tab="activeTab === 'weather'"
      :network="networkStatus"
      :weather="weatherData"
      :busy="busy || offline"
      :scan-results="scanResults"
      :scanning="scanning"
      :feedback-text="feedbackText"
      :feedback-error="feedbackError"
      @scan="handleScanWifi"
      @update-wifi="applyWifiRequest"
      @toggle-qr="handleToggleQr"
      @save-weather="handleSaveWeather"
      @refresh="handleRefreshWeather"
      @save-ca="handleSaveCa"
    />

    <HistoryView
      v-else-if="activeTab === 'history'"
      :is-mock="isMock"
      :sensor="systemInfo.sensor"
      :weather="weatherData?.state"
      @settings="activeTab = 'device'"
    />

    <AlarmBuzzerCard
      v-else-if="activeTab === 'alarm'"
      :config="alarmConfig"
      :runtime="alarmRuntime"
      :busy="alarmBusy || offline"
      :feedback-text="alarmFeedback"
      :feedback-error="alarmFeedbackError"
      @save="handleSaveAlarm"
      @test-beep="handleTestBeep"
      @stop-beep="handleStopBeep"
    />
    <DeviceView
      v-else
      :info="systemInfo"
      :offline="offline"
      :ota-status="otaStatus"
      :is-mock="isMock"
      @refresh-ota="refreshOtaOnly"
      @confirm-ota="handleConfirmOta"
      @rollback-ota="handleRollbackOta"
    />

    <PreviewToolbar v-if="showToolbar && (activeTab === 'overview' || activeTab === 'appearance')" v-model="scenario" />
    </div>
  </main>
</template>

<style scoped>
.workspace {
  display: flex;
  flex-direction: column;
  gap: inherit;
}

.header-right {
  display: flex;
  align-items: center;
  gap: 8px;
}

.ota-banner {
  background: var(--warn-bg);
  color: var(--warn-text);
  border-radius: var(--radius-md);
  padding: 12px 14px;
  font-size: 13px;
  font-weight: 600;
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}

.ota-banner-actions {
  display: flex;
  gap: 8px;
}
</style>

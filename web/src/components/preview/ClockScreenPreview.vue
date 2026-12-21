<script setup lang="ts">
/**
 * 功能：按 ui_tokens.json 的 480x320 精确坐标与浅/深调色板等比渲染真实桌面时钟预览画面。
 * 参数：data 当前要呈现的时钟视图模型；brightnessPercent 模拟屏幕背光亮度（仅作轻微亮度表现）。
 * 用法：<ClockScreenPreview :data="previewData" :brightness-percent="98" />
 */
import { computed } from 'vue';
import { UI_CANVAS, UI_PALETTES, UI_RECTS } from '../../generated/uiTokens';
import type { ClockPreviewData } from '../../types/ui';
import { formatUptimeClock, getDayPeriodLabel } from '../../utils/appearance';
import WeatherIcon from './WeatherIcon.vue';

const props = withDefaults(
  defineProps<{
    data: ClockPreviewData;
    brightnessPercent?: number;
  }>(),
  { brightnessPercent: 100 },
);

const WEEKDAYS = ['星期日', '星期一', '星期二', '星期三', '星期四', '星期五', '星期六'];

const palette = computed(() => UI_PALETTES[props.data.theme]);

const periodLabel = computed(() => {
  if (!props.data.timeSynced || props.data.use24Hour) {
    return '';
  }
  return getDayPeriodLabel(props.data.hour);
});

const displayTime = computed(() => {
  if (!props.data.timeSynced) {
    return '--:--';
  }
  let h = props.data.hour;
  if (!props.data.use24Hour) {
    h = h % 12;
    if (h === 0) h = 12;
    return `${h}:${String(props.data.minute).padStart(2, '0')}`;
  }
  return `${String(h).padStart(2, '0')}:${String(props.data.minute).padStart(2, '0')}`;
});

const displaySecond = computed(() => {
  const sec = props.data.timeSynced ? props.data.second : props.data.uptimeSeconds % 60;
  return String(sec).padStart(2, '0');
});

const dateLine = computed(() => {
  if (!props.data.timeSynced) {
    return `等待网络校时 · 运行 ${formatUptimeClock(props.data.uptimeSeconds)}`;
  }
  const wd = WEEKDAYS[props.data.weekday] ?? '星期日';
  return `${props.data.month}月${props.data.day}日  ${wd}`;
});

const indoorText = computed(() => {
  if (!props.data.sensorValid) return '--°C  未检测到';
  const temp = `${props.data.indoorTempC?.toFixed(1) ?? '--'}°C`;
  if (props.data.indoorPressureKpa === null) {
    return temp;
  }
  // 仅预览复现 ESP32 的单精度乘法。例如 101.35 kPa 显示 101.4，详情仍保留两位。
  const tenths = Math.round(Math.fround(Math.fround(props.data.indoorPressureKpa) * 10));
  return `${temp}  ${(tenths / 10).toFixed(1)} kPa`;
});

const hasForecast = computed(() => props.data.forecast.some((item) => item.valid));

// 用轻微透明度衰减体现夜间自动降亮度效果，但保持预览依然清晰可读
const screenDimFilter = computed(() => {
  const factor = 0.72 + (Math.min(100, Math.max(4, props.brightnessPercent)) / 100) * 0.28;
  return `brightness(${factor.toFixed(3)})`;
});

function rectStyle(key: string) {
  const r = UI_RECTS[key];
  return {
    left: `${(r.x / UI_CANVAS.width) * 100}%`,
    top: `${(r.y / UI_CANVAS.height) * 100}%`,
    width: `${(r.w / UI_CANVAS.width) * 100}%`,
    height: `${(r.h / UI_CANVAS.height) * 100}%`,
    borderRadius: `${(r.r / UI_CANVAS.width) * 100}% / ${(r.r / UI_CANVAS.height) * 100}%`,
  };
}
</script>

<template>
  <div class="clock-bezel" aria-label="480×320 屏幕实时预览">
    <div
      class="clock-screen"
      :style="{
        backgroundColor: palette.canvas,
        color: palette.textPrimary,
        filter: screenDimFilter,
      }"
    >
      <!-- 顶部状态条：左侧显示城市与时钟名，右侧图标前显示局域网/热点 IP -->
      <div class="region top-bar" :style="rectStyle('topBar')">
        <span class="top-title" :style="{ color: palette.textSecondary }">
          {{ data.locationText }}
        </span>
        <div class="top-right">
          <span v-if="data.ipText" class="top-ip" :style="{ color: palette.textSecondary }">
            {{ data.ipText }}
          </span>
          <div class="top-icons">
          <!-- TF 卡只读徽章 -->
          <span
            v-if="data.tfMounted"
            class="tf-mini"
            :title="'TF 卡已只读挂载'"
          >
            <svg viewBox="0 0 14 16" width="11" height="13" aria-hidden="true">
              <rect x="1" y="1" width="12" height="14" rx="2.5" :fill="palette.ok" />
              <rect x="3.5" y="3.5" width="2" height="3.5" rx="0.5" :fill="palette.canvas" />
              <rect x="6.5" y="3.5" width="2" height="3.5" rx="0.5" :fill="palette.canvas" />
            </svg>
          </span>
          <!-- Wi-Fi 信号格 -->
          <svg viewBox="0 0 16 14" width="14" height="12" aria-hidden="true">
            <rect
              x="1"
              y="9"
              width="3"
              height="4.5"
              rx="1"
              :fill="data.wifiConnected ? palette.ok : data.apMode ? palette.accent : palette.textSecondary"
            />
            <rect
              x="6"
              y="5.5"
              width="3"
              height="8"
              rx="1"
              :fill="data.wifiConnected ? palette.ok : data.apMode ? palette.accent : palette.textSecondary"
            />
            <rect
              x="11"
              y="1.5"
              width="3"
              height="12"
              rx="1"
              :fill="data.wifiConnected || data.apMode ? (data.wifiConnected ? palette.ok : palette.accent) : palette.cardMuted"
            />
          </svg>
          <!-- 当前外观太阳/月亮 -->
          <svg v-if="data.theme === 'light'" viewBox="0 0 16 16" width="13" height="13" aria-hidden="true">
            <circle cx="8" cy="8" r="3.6" :fill="palette.warm" />
            <g :stroke="palette.warm" stroke-width="1.6" stroke-linecap="round">
              <line x1="8" y1="1.2" x2="8" y2="2.8" />
              <line x1="8" y1="13.2" x2="8" y2="14.8" />
              <line x1="1.2" y1="8" x2="2.8" y2="8" />
              <line x1="13.2" y1="8" x2="14.8" y2="8" />
            </g>
          </svg>
          <svg v-else viewBox="0 0 16 16" width="13" height="13" aria-hidden="true">
            <path
              d="M11.6 10.6A5.2 5.2 0 0 1 5.4 4.4a5.5 5.5 0 1 0 6.2 6.2Z"
              :fill="palette.accent"
            />
          </svg>
        </div>
        </div>
      </div>

      <!-- 扫码配网模式覆盖主视觉区（白底黑码，深浅模式均易扫） -->
      <template v-if="data.showQrOverlay">
        <div
          class="region qr-card"
          :style="{
            left: '2.92%',
            top: '11.88%',
            width: '40.83%',
            height: '61.25%',
            borderRadius: '3.33% / 5%',
          }"
        >
          <svg viewBox="0 0 21 21" class="qr-svg" aria-hidden="true">
            <rect x="0" y="0" width="7" height="7" rx="1" fill="#111827" />
            <rect x="1" y="1" width="5" height="5" fill="#ffffff" />
            <rect x="2" y="2" width="3" height="3" fill="#111827" />
            <rect x="14" y="0" width="7" height="7" rx="1" fill="#111827" />
            <rect x="15" y="1" width="5" height="5" fill="#ffffff" />
            <rect x="16" y="2" width="3" height="3" fill="#111827" />
            <rect x="0" y="14" width="7" height="7" rx="1" fill="#111827" />
            <rect x="1" y="15" width="5" height="5" fill="#ffffff" />
            <rect x="2" y="16" width="3" height="3" fill="#111827" />
            <path d="M9 1h2v2H9zM9 5h1v2H9zM11 4h2v3h-2zM1 9h3v2H1zM6 9h2v2H6zM9 8h4v2H9zM14 9h3v2h-3zM18 9h2v3h-2zM9 12h2v3H9zM12 11h3v2h-3zM16 13h4v2h-4zM9 16h3v2H9zM13 16h2v4h-2zM16 17h4v3h-4zM10 19h2v2h-2z" fill="#111827" />
          </svg>
        </div>
        <div
          class="region card qr-guide"
          :style="{
            left: '46.25%',
            top: '11.88%',
            width: '50.83%',
            height: '61.25%',
            borderRadius: '3.33% / 5%',
            backgroundColor: palette.card,
          }"
        >
          <strong class="qr-heading" :style="{ color: palette.textPrimary }">扫码配网</strong>
          <span class="qr-ssid" :style="{ color: palette.accent }">{{ data.apSsid || 'WeatherClock-A1B2C3' }}</span>
          <span class="qr-step" :style="{ color: palette.textSecondary }">1. 相机扫码连开放热点</span>
          <span class="qr-step" :style="{ color: palette.textSecondary }">2. 访问 http://{{ data.apIp || '192.168.4.1' }}</span>
          <span class="qr-step" :style="{ color: palette.textSecondary }">3. 选择家庭 Wi-Fi 保存</span>
        </div>
      </template>

      <!-- 主视觉左卡：大字时钟 -->
      <template v-else>
      <div
        class="region card clock-card"
        :style="[rectStyle('clockCard'), { backgroundColor: palette.card }]"
      >
        <span
          v-if="periodLabel"
          class="clock-period-pill"
          :style="{ backgroundColor: palette.cardMuted, color: palette.textSecondary }"
        >
          {{ periodLabel }}
        </span>
        <div class="clock-time-row">
          <span class="clock-digits" :style="{ color: palette.textPrimary }">
            {{ displayTime }}
          </span>
          <span
            v-if="data.showSeconds"
            class="clock-seconds"
            :style="{ color: palette.textSecondary }"
          >
            {{ displaySecond }}
          </span>
        </div>
        <div class="clock-date" :style="{ color: palette.textSecondary }">
          {{ dateLine }}
        </div>
      </div>

      <!-- 主视觉右卡：当天天气 -->
      <div
        class="region card weather-card"
        :style="[rectStyle('weatherCard'), { backgroundColor: palette.card }]"
      >
        <div class="weather-icon-slot">
          <WeatherIcon :name="data.weatherIcon" :palette="palette" :size="56" />
        </div>
        <div class="weather-temp" :style="{ color: palette.textPrimary }">
          {{ data.weatherValid && data.outdoorTempC !== null ? `${data.outdoorTempC}°` : '--°' }}
        </div>
        <div
          class="weather-main-text"
          :style="{ color: data.weatherValid ? palette.textPrimary : palette.textSecondary }"
        >
          {{ data.weatherText }}
        </div>
        <div class="weather-sub-text" :style="{ color: palette.textSecondary }">
          {{ data.weatherSubText }}
        </div>
      </div>
      </template>

      <!-- 与实体屏一致，湿度占用标题行，避免挤压温度和气压。 -->
      <div
        class="region card indoor-card"
        :style="[rectStyle('indoorCard'), { backgroundColor: palette.card }]"
      >
        <span class="mini-label" :style="{ color: palette.textSecondary }">
          {{ data.indoorHumidityPct !== null ? `室内 · ${data.indoorHumidityPct}%` : data.sensorModel.length > 6 ? data.sensorModel : data.sensorModel ? `室内 · ${data.sensorModel}` : '室内' }}
        </span>
        <span
          class="indoor-value"
          :style="{ color: data.sensorValid ? palette.textPrimary : palette.textSecondary }"
        >
          {{ indoorText }}
        </span>
      </div>

      <!-- 底部右卡：未来 3 天预报 -->
      <div
        class="region card forecast-card"
        :style="[rectStyle('forecastCard'), { backgroundColor: palette.card }]"
      >
        <div v-if="data.showQrOverlay" class="forecast-empty" :style="{ color: palette.textSecondary }">
          开放热点 · 联网后自动关闭
        </div>
        <div v-else-if="!hasForecast" class="forecast-empty" :style="{ color: palette.textSecondary }">
          未来三天预报 · 待接入天气源
        </div>
        <div v-else class="forecast-grid">
          <div v-for="item in data.forecast" :key="item.dayLabel" class="forecast-col">
            <span class="forecast-day" :style="{ color: palette.textSecondary }">{{ item.dayLabel }}</span>
            <WeatherIcon :name="item.icon" :palette="palette" :size="20" :animate="false" />
            <span class="forecast-range" :style="{ color: palette.textPrimary }">
              {{ item.lowC }}/{{ item.highC }}°
            </span>
          </div>
        </div>
      </div>
    </div>
  </div>
</template>

<style scoped>
.clock-bezel {
  width: 100%;
  padding: 10px;
  border-radius: 20px;
  background: linear-gradient(155deg, #242a32 0%, #15191f 100%);
  box-shadow: 0 12px 30px rgba(15, 23, 42, 0.16), inset 0 1px 0 rgba(255, 255, 255, 0.08);
}

.clock-screen {
  position: relative;
  width: 100%;
  aspect-ratio: 480 / 320;
  border-radius: 12px;
  overflow: hidden;
  transition: background-color 0.28s ease, color 0.28s ease, filter 0.28s ease;
  font-variant-numeric: tabular-nums;
  container-type: inline-size;
}

.region {
  position: absolute;
}

.card {
  transition: background-color 0.28s ease;
}

.top-bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 0 0.6cqi;
}

.top-title {
  font-size: 2.9cqi;
  font-weight: 500;
  letter-spacing: 0.01em;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.top-right {
  display: flex;
  align-items: center;
  gap: 2.2cqi;
  flex-shrink: 0;
}

.top-ip {
  font-size: 2.6cqi;
  font-weight: 500;
  letter-spacing: 0.01em;
  white-space: nowrap;
  opacity: 0.88;
}

.top-icons {
  display: flex;
  align-items: center;
  gap: 1.6cqi;
}

.tf-mini {
  display: inline-flex;
  align-items: center;
}

.clock-card {
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: 2cqi;
  padding: 2.6cqi 3cqi;
}

.clock-period-pill {
  padding: 0.7cqi 2.2cqi;
  border-radius: 999px;
  font-size: 2.6cqi;
  font-weight: 600;
  line-height: 1.25;
  white-space: nowrap;
}

.clock-time-row {
  display: flex;
  align-items: baseline;
  justify-content: center;
  gap: 1.8cqi;
  line-height: 1;
}

.clock-digits {
  font-size: 16.5cqi;
  font-weight: 700;
  letter-spacing: -0.04em;
  line-height: 1;
}

.clock-seconds {
  font-size: 6cqi;
  font-weight: 600;
  line-height: 1;
  opacity: 0.82;
}

.clock-date {
  font-size: 3.1cqi;
  font-weight: 500;
  white-space: nowrap;
}

.weather-card {
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: 1.1cqi;
  padding: 2.2cqi 1.5cqi;
  text-align: center;
}

.weather-icon-slot {
  display: flex;
  align-items: center;
  justify-content: center;
  height: 12cqi;
}

.weather-icon-slot :deep(svg) {
  width: 12.2cqi;
  height: 12.2cqi;
}

.weather-temp {
  font-size: 7.4cqi;
  font-weight: 700;
  line-height: 1.05;
  letter-spacing: -0.03em;
}

.weather-main-text {
  font-size: 3.2cqi;
  font-weight: 600;
}

.weather-sub-text {
  font-size: 2.3cqi;
  font-weight: 500;
  white-space: nowrap;
}

.indoor-card {
  display: flex;
  flex-direction: column;
  justify-content: center;
  gap: 0.8cqi;
  padding: 0 2.6cqi;
}

.mini-label {
  font-size: 2.4cqi;
  font-weight: 500;
}

.indoor-value {
  font-size: 3.15cqi;
  font-weight: 700;
  white-space: nowrap;
}

.forecast-card {
  display: flex;
  align-items: center;
  justify-content: center;
  padding: 0 1.6cqi;
}

.forecast-empty {
  font-size: 2.85cqi;
  font-weight: 500;
}

.forecast-grid {
  width: 100%;
  display: grid;
  grid-template-columns: repeat(3, 1fr);
  gap: 1cqi;
}

.forecast-col {
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: 0.35cqi;
}

.forecast-col :deep(svg) {
  width: 4.1cqi;
  height: 4.1cqi;
}

.forecast-day {
  font-size: 2.25cqi;
  font-weight: 500;
}

.forecast-range {
  font-size: 2.55cqi;
  font-weight: 600;
}

.qr-card {
  background: #ffffff;
  display: flex;
  align-items: center;
  justify-content: center;
  padding: 3.5cqi;
}

.qr-svg {
  width: 100%;
  height: 100%;
  shape-rendering: crispEdges;
}

.qr-guide {
  display: flex;
  flex-direction: column;
  justify-content: center;
  gap: 2.2cqi;
  padding: 0 3.6cqi;
}

.qr-heading {
  font-size: 4.1cqi;
  font-weight: 700;
}

.qr-ssid {
  font-size: 3.1cqi;
  font-weight: 700;
}

.qr-step {
  font-size: 2.8cqi;
  font-weight: 500;
}
</style>

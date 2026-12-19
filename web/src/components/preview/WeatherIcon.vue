<script setup lang="ts">
/**
 * 功能：渲染与固件 src/ui/weather_icons.cpp 同构的多层彩色 SVG 天气图标，透明适配浅/深背景。
 * 参数：name 天气图标枚举、palette 当前主题调色板、size 显示边长、animate 是否启用温和微动效。
 * 用法：<WeatherIcon name="sunny" :palette="palette" :size="62" :animate="true" />
 */
import type { UiPalette } from '../../generated/uiTokens';
import type { WeatherIconId } from '../../types/ui';

withDefaults(
  defineProps<{
    name: WeatherIconId;
    palette: UiPalette;
    size?: number;
    animate?: boolean;
  }>(),
  { size: 62, animate: true },
);
</script>

<template>
  <svg
    :width="size"
    :height="size"
    viewBox="0 0 64 64"
    fill="none"
    :class="['weather-svg', { 'is-animated': animate }]"
    aria-hidden="true"
  >
    <!-- 晴（日） -->
    <g v-if="name === 'sunny'">
      <g class="anim-spin">
        <line x1="32" y1="7" x2="32" y2="14" :stroke="palette.warm" stroke-width="3.6" stroke-linecap="round" />
        <line x1="32" y1="50" x2="32" y2="57" :stroke="palette.warm" stroke-width="3.6" stroke-linecap="round" />
        <line x1="7" y1="32" x2="14" y2="32" :stroke="palette.warm" stroke-width="3.6" stroke-linecap="round" />
        <line x1="50" y1="32" x2="57" y2="32" :stroke="palette.warm" stroke-width="3.6" stroke-linecap="round" />
        <line x1="14.3" y1="14.3" x2="19.3" y2="19.3" :stroke="palette.warm" stroke-width="3.6" stroke-linecap="round" />
        <line x1="44.7" y1="44.7" x2="49.7" y2="49.7" :stroke="palette.warm" stroke-width="3.6" stroke-linecap="round" />
        <line x1="49.7" y1="14.3" x2="44.7" y2="19.3" :stroke="palette.warm" stroke-width="3.6" stroke-linecap="round" />
        <line x1="19.3" y1="44.7" x2="14.3" y2="49.7" :stroke="palette.warm" stroke-width="3.6" stroke-linecap="round" />
      </g>
      <circle cx="32" cy="32" r="14" :fill="palette.warm" />
    </g>

    <!-- 晴（夜） -->
    <g v-else-if="name === 'clear_night'">
      <path
        d="M39 14c-10 2-17 11-16 21 1 11 10 19 21 19 5 0 9-1.6 12-4.2C44 51 34 43 33 32c-1-7 2-14 6-18Z"
        :fill="palette.accent"
        transform="translate(-4 -2)"
      />
      <circle class="anim-twinkle" cx="46" cy="18" r="2.6" :fill="palette.warm" />
      <circle class="anim-twinkle delay" cx="52" cy="29" r="1.8" :fill="palette.accent" />
    </g>

    <!-- 晴转多云 -->
    <g v-else-if="name === 'partly_cloudy'">
      <g class="anim-pulse">
        <circle cx="42" cy="22" r="10.5" :fill="palette.warm" />
        <line x1="42" y1="6" x2="42" y2="9" :stroke="palette.warm" stroke-width="2.8" stroke-linecap="round" />
        <line x1="55" y1="22" x2="58" y2="22" :stroke="palette.warm" stroke-width="2.8" stroke-linecap="round" />
        <line x1="51.2" y1="12.8" x2="53.4" y2="10.6" :stroke="palette.warm" stroke-width="2.8" stroke-linecap="round" />
      </g>
      <g class="anim-float">
        <path
          d="M19 47h24a9 9 0 0 0 1.4-17.9A12.5 12.5 0 0 0 21 27a9.8 9.8 0 0 0-2 19.4V47Z"
          :fill="palette.cloud"
        />
      </g>
    </g>

    <!-- 多云 -->
    <g v-else-if="name === 'cloudy'">
      <path
        d="M27 36h19a7.5 7.5 0 0 0 1.2-14.9 10.5 10.5 0 0 0-19.5-2A8 8 0 0 0 27 36Z"
        :fill="palette.cloudShadow"
      />
      <g class="anim-float">
        <path
          d="M17 49h26a9 9 0 0 0 1.4-17.9 12.5 12.5 0 0 0-23.3-2.2A9.8 9.8 0 0 0 17 49Z"
          :fill="palette.cloud"
        />
      </g>
    </g>

    <!-- 阴 -->
    <g v-else-if="name === 'overcast'">
      <path
        d="M16 44h32a9.5 9.5 0 0 0 1.2-18.9 13 13 0 0 0-24.6-2.5A10.5 10.5 0 0 0 16 44Z"
        :fill="palette.cloudShadow"
      />
    </g>

    <!-- 小雨 -->
    <g v-else-if="name === 'rain_light'">
      <path
        d="M16 39h30a8.8 8.8 0 0 0 1.2-17.5 12 12 0 0 0-22.8-2.2A9.5 9.5 0 0 0 16 39Z"
        :fill="palette.cloud"
      />
      <g class="anim-rain">
        <line x1="22" y1="45" x2="18.5" y2="54" :stroke="palette.rain" stroke-width="3.2" stroke-linecap="round" />
        <line x1="33" y1="45" x2="29.5" y2="54" :stroke="palette.rain" stroke-width="3.2" stroke-linecap="round" />
        <line x1="44" y1="45" x2="40.5" y2="54" :stroke="palette.rain" stroke-width="3.2" stroke-linecap="round" />
      </g>
    </g>

    <!-- 大雨 -->
    <g v-else-if="name === 'rain_heavy'">
      <path
        d="M15 37h33a9 9 0 0 0 1.3-17.9 12.2 12.2 0 0 0-23.3-2.2A9.6 9.6 0 0 0 15 37Z"
        :fill="palette.cloudShadow"
      />
      <g class="anim-rain fast">
        <line x1="18" y1="42" x2="13" y2="55" :stroke="palette.rain" stroke-width="3.3" stroke-linecap="round" />
        <line x1="28" y1="44" x2="23" y2="57" :stroke="palette.rain" stroke-width="3.3" stroke-linecap="round" />
        <line x1="38" y1="42" x2="33" y2="55" :stroke="palette.rain" stroke-width="3.3" stroke-linecap="round" />
        <line x1="48" y1="44" x2="43" y2="57" :stroke="palette.rain" stroke-width="3.3" stroke-linecap="round" />
      </g>
    </g>

    <!-- 雷阵雨 -->
    <g v-else-if="name === 'thunderstorm'">
      <path
        d="M15 35h33a8.8 8.8 0 0 0 1.3-17.5 12 12 0 0 0-23-2.1A9.4 9.4 0 0 0 15 35Z"
        :fill="palette.cloudShadow"
      />
      <path
        class="anim-flash"
        d="M35 34L24 47h8l-3 12 13-15h-8l1-10Z"
        :fill="palette.warm"
      />
      <line x1="19" y1="42" x2="16" y2="50" :stroke="palette.rain" stroke-width="2.6" stroke-linecap="round" />
      <line x1="46" y1="42" x2="43" y2="50" :stroke="palette.rain" stroke-width="2.6" stroke-linecap="round" />
    </g>

    <!-- 雪 -->
    <g v-else-if="name === 'snow'">
      <path
        d="M16 39h30a8.8 8.8 0 0 0 1.2-17.5 12 12 0 0 0-22.8-2.2A9.5 9.5 0 0 0 16 39Z"
        :fill="palette.cloud"
      />
      <g class="anim-snow">
        <circle cx="21" cy="48" r="3" :fill="palette.snow" />
        <circle cx="32" cy="53" r="3" :fill="palette.snow" />
        <circle cx="43" cy="48" r="3" :fill="palette.snow" />
      </g>
    </g>

    <!-- 雾霾 -->
    <g v-else-if="name === 'fog'">
      <path
        d="M17 33h29a8 8 0 0 0 1.2-15.9 11 11 0 0 0-21-2A8.5 8.5 0 0 0 17 33Z"
        :fill="palette.cloudShadow"
      />
      <line x1="14" y1="41" x2="50" y2="41" :stroke="palette.textSecondary" stroke-width="3.6" stroke-linecap="round" />
      <line x1="19" y1="49" x2="45" y2="49" :stroke="palette.textSecondary" stroke-width="3.6" stroke-linecap="round" />
    </g>

    <!-- 大风 -->
    <g v-else-if="name === 'windy'">
      <path d="M12 24h29a5 5 0 1 0-4.6-7" :stroke="palette.accent" stroke-width="3.6" stroke-linecap="round" />
      <path d="M10 34h37a5.5 5.5 0 1 1-5 7.5" :stroke="palette.cloud" stroke-width="3.6" stroke-linecap="round" />
      <path d="M16 44h20" :stroke="palette.textSecondary" stroke-width="3.4" stroke-linecap="round" />
    </g>

    <!-- 待接入占位 -->
    <g v-else>
      <path
        d="M17 39h29a8.5 8.5 0 0 0 1.2-16.9 11.6 11.6 0 0 0-22.2-2.2A9.2 9.2 0 0 0 17 39Z"
        :fill="palette.cardMuted"
      />
      <circle cx="24" cy="48" r="2.6" :fill="palette.textSecondary" opacity="0.65" />
      <circle cx="32" cy="48" r="2.6" :fill="palette.textSecondary" opacity="0.65" />
      <circle cx="40" cy="48" r="2.6" :fill="palette.textSecondary" opacity="0.65" />
    </g>
  </svg>
</template>

<style scoped>
.weather-svg {
  display: block;
  overflow: visible;
}

.is-animated .anim-spin {
  transform-origin: 32px 32px;
  animation: slow-spin 28s linear infinite;
}

.is-animated .anim-float {
  animation: soft-float 4.2s ease-in-out infinite;
}

.is-animated .anim-pulse {
  transform-origin: 42px 22px;
  animation: soft-pulse 3.6s ease-in-out infinite;
}

.is-animated .anim-rain {
  animation: soft-rain 1.8s ease-in-out infinite;
}

.is-animated .anim-rain.fast {
  animation-duration: 1.2s;
}

.is-animated .anim-snow {
  animation: soft-snow 2.8s ease-in-out infinite;
}

.is-animated .anim-twinkle {
  animation: soft-twinkle 2.6s ease-in-out infinite;
}

.is-animated .anim-twinkle.delay {
  animation-delay: 1.1s;
}

.is-animated .anim-flash {
  animation: soft-flash 2.8s ease-in-out infinite;
}

@keyframes slow-spin {
  from { transform: rotate(0deg); }
  to { transform: rotate(360deg); }
}

@keyframes soft-float {
  0%, 100% { transform: translateY(0px); }
  50% { transform: translateY(-2.5px); }
}

@keyframes soft-pulse {
  0%, 100% { transform: scale(1); }
  50% { transform: scale(1.04); }
}

@keyframes soft-rain {
  0%, 100% { transform: translate(0, 0); opacity: 0.9; }
  50% { transform: translate(-1.5px, 2.5px); opacity: 0.55; }
}

@keyframes soft-snow {
  0%, 100% { transform: translateY(0); opacity: 0.95; }
  50% { transform: translateY(2.5px); opacity: 0.65; }
}

@keyframes soft-twinkle {
  0%, 100% { opacity: 1; }
  50% { opacity: 0.35; }
}

@keyframes soft-flash {
  0%, 70%, 100% { opacity: 1; }
  80% { opacity: 0.45; }
}
</style>

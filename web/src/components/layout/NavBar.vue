<script setup lang="ts">
/**
 * 功能：响应式 5 项导航栏（总览 / 外观 / 联网 / 设备 / 规划），手机端吸附底部悬浮胶囊栏。
 */
import type { AdminTabId } from '../../types/ui';

defineProps<{
  modelValue: AdminTabId;
}>();

const emit = defineEmits<{
  'update:modelValue': [value: AdminTabId];
}>();

const TABS: Array<{ id: AdminTabId; label: string }> = [
  { id: 'overview', label: '总览' },
  { id: 'appearance', label: '外观' },
  { id: 'network', label: '联网' },
  { id: 'history', label: '历史' },
  { id: 'device', label: '设备' },
];
</script>

<template>
  <nav class="nav-shell" aria-label="后台导航">
    <div class="nav-track">
      <button
        v-for="tab in TABS"
        :key="tab.id"
        type="button"
        :class="['nav-item', { active: modelValue === tab.id }]"
        @click="emit('update:modelValue', tab.id)"
      >
        <svg v-if="tab.id === 'overview'" viewBox="0 0 20 20" width="18" height="18" fill="none" aria-hidden="true">
          <rect x="3" y="3" width="6" height="6" rx="1.8" stroke="currentColor" stroke-width="1.7" />
          <rect x="11" y="3" width="6" height="6" rx="1.8" stroke="currentColor" stroke-width="1.7" />
          <rect x="3" y="11" width="14" height="6" rx="1.8" stroke="currentColor" stroke-width="1.7" />
        </svg>
        <svg v-else-if="tab.id === 'appearance'" viewBox="0 0 20 20" width="18" height="18" fill="none" aria-hidden="true">
          <circle cx="10" cy="10" r="3.4" stroke="currentColor" stroke-width="1.7" />
          <path d="M10 2.5v2M10 15.5v2M2.5 10h2M15.5 10h2M4.7 4.7l1.4 1.4M13.9 13.9l1.4 1.4M15.3 4.7l-1.4 1.4M6.1 13.9l-1.4 1.4" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" />
        </svg>
        <svg v-else-if="tab.id === 'network'" viewBox="0 0 20 20" width="18" height="18" fill="none" aria-hidden="true">
          <path d="M3 7.5a11 11 0 0 1 14 0M5.8 10.7a7 7 0 0 1 8.4 0M8.6 13.9a3 3 0 0 1 2.8 0" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" />
          <circle cx="10" cy="16.2" r="1.1" fill="currentColor" />
        </svg>
        <svg v-else-if="tab.id === 'history'" viewBox="0 0 20 20" width="18" height="18" fill="none" aria-hidden="true">
          <path d="M3 15.5l4.2-4.5 3.3 2.5L16.5 6.5" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round" />
          <circle cx="7.2" cy="11" r="1.2" fill="currentColor" />
          <circle cx="10.5" cy="13.5" r="1.2" fill="currentColor" />
          <circle cx="16.5" cy="6.5" r="1.2" fill="currentColor" />
        </svg>
        <svg v-else viewBox="0 0 20 20" width="18" height="18" fill="none" aria-hidden="true">
          <rect x="5" y="5" width="10" height="10" rx="2" stroke="currentColor" stroke-width="1.7" />
          <path d="M8 2.5v2.5M12 2.5v2.5M8 15v2.5M12 15v2.5M2.5 8H5M2.5 12H5M15 8h2.5M15 12h2.5" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" />
        </svg>
        <span>{{ tab.label }}</span>
      </button>
    </div>
  </nav>
</template>

<style scoped>
.nav-shell {
  display: flex;
  justify-content: center;
}

.nav-track {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  padding: 5px;
  border-radius: 999px;
  background: var(--bg-card);
  box-shadow: var(--shadow-card);
}

.nav-item {
  border: none;
  border-radius: 999px;
  padding: 8px 14px;
  background: transparent;
  color: var(--text-secondary);
  font-size: 14px;
  font-weight: 600;
  display: inline-flex;
  align-items: center;
  gap: 6px;
  cursor: pointer;
  transition: background-color 0.2s ease, color 0.2s ease;
}

.nav-item:hover {
  color: var(--text-primary);
}

.nav-item.active {
  background: var(--accent-soft);
  color: var(--accent);
}

@media (max-width: 767px) {
  .nav-shell {
    position: fixed;
    left: 10px;
    right: 10px;
    bottom: calc(10px + env(safe-area-inset-bottom, 0px));
    z-index: 40;
  }

  .nav-track {
    width: 100%;
    display: grid;
    grid-template-columns: repeat(5, 1fr);
    padding: 5px;
    box-shadow: 0 10px 30px rgba(15, 23, 42, 0.14);
  }

  .nav-item {
    flex-direction: column;
    gap: 2px;
    padding: 7px 2px;
    font-size: 11px;
  }
}
</style>

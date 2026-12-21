<script setup lang="ts">
import type { AdminTabId } from '../../types/ui';

// 两种布局共享当前页和图标，例如 <NavBar v-model="activeTab" />，窄屏只隐藏名称的后半部分。
const current = defineModel<AdminTabId>({ required: true });
const tabs: Record<AdminTabId, string[]> = {
  overview: ['总览', '', 'M3 9l9-7 9 7v12h-6v-8H9v8H3z'],
  appearance: ['外观', '设置', 'M16 12a4 4 0 1 1-8 0 4 4 0 1 1 8 0M12 2v2m0 16v2M2 12h2m16 0h2M5 5l1 1m12 12 1 1M5 19l1-1M18 6l1-1'],
  network: ['网络', '管理', 'M2 8q10-9 20 0M5 12q7-6 14 0M8 16q4-4 8 0M12 20v-1'],
  weather: ['天气', '设置', 'M6 19a5 5 0 0 1-1-10 7 7 0 0 1 14 1 4.6 4.6 0 0 1-1 9z'],
  history: ['历史', '数据', 'M2 15l6-6 5 5 9-10M2 20h20'],
  alarm: ['闹钟', '管理', 'M20 13a8 8 0 1 1-16 0 8 8 0 1 1 16 0M12 9v4l3 2M3 5l3-3m12 0 3 3M6 19l-2 3m14-3 2 3'],
  device: ['设备', '管理', 'M2 4h20v13H2zM12 17v4m-5 0h10'],
};

/** 从长列表切换时回到新页顶部，例如 selectTab('history')。 */
function selectTab(id: AdminTabId) {
  current.value = id;
  window.scrollTo(0,0);
}
</script>

<template>
  <nav aria-label="后台导航">
    <button v-for="([label,suffix,path],id) in tabs" :key="id" :aria-current="current === id ? 'page' : undefined" @click="selectTab(id)">
      <svg viewBox="0 0 24 24" width="19" height="19" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path :d="path" /></svg>
      <span>{{ label }}<span>{{ suffix }}</span></span>
    </button>
  </nav>
</template>

<style scoped>
nav {display:flex; gap:4px; justify-content:center; align-self:start;position:sticky;top:14px;z-index:40}
button {display:flex;align-items:center;gap:9px;color:var(--text-secondary);background:none;border:none;border-radius:12px;padding:12px;font-size:14px;cursor:pointer;transition:background .18s}
button:hover {background:var(--bg-chip);color:white}
button[aria-current] {background:var(--accent-soft);color:var(--accent);font-weight:600}
@media(min-width:1050px){
  nav {grid-column:1;grid-row:2;flex-direction:column;gap:9px}
  button {padding:15px;gap:14px;font-size:16px}
}
@media(max-width:1049px){
  nav {align-self:stretch;background:#0a1f41;border-radius:16px;padding:5px;box-shadow:var(--shadow-card)}
  button {justify-content:center;flex:1;padding:10px 0}
}
@media(max-width:767px){
  nav {position:fixed;inset:auto 7px calc(8px + env(safe-area-inset-bottom));gap:0}
  button {flex-direction:column;gap:4px;padding:7px 0;font-size:11px}
  span span {display:none}
}
</style>

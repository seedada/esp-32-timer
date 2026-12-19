/**
 * 功能：挂载 Vue 3 管理后台应用。
 * 参数：无。
 * 用法：由 index.html 入口脚本加载。
 */
import { createApp } from 'vue';
import './styles/base.css';
import App from './App.vue';

createApp(App).mount('#app');

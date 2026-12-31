/**
 * 功能：Vite 构建配置，面向 ESP32 固件内嵌场景控制产物体积并支持本地代理调试。
 * 参数：通过环境变量 VITE_DEVICE_HOST 可把 /api 代理到局域网真实设备（默认不启用）。
 * 用法：pnpm dev（本地模拟数据开发）；pnpm build（输出至 dist/ 供固件内嵌）。
 */
import { readFileSync } from 'node:fs';
import { defineConfig, loadEnv } from 'vite';
import vue from '@vitejs/plugin-vue';
import { version } from './package.json';

export default defineConfig(({ command, mode, isPreview }) => {
  // 固件升级时若漏改包版本，直接阻止生成版本不一致的内嵌网页。
  const ini = readFileSync(new URL('../firmware/platformio.ini', import.meta.url), 'utf8');
  const firmwareVersion = ini.match(/^\s*-D\s+CLOCK_V2_VERSION=\\"([^"\\]+)\\"/m)?.[1];
  if (!firmwareVersion || firmwareVersion !== version) {
    throw new Error(`firmware/platformio.ini 的 CLOCK_V2_VERSION (${firmwareVersion ?? '未找到'}) 与 web/package.json (${version}) 不一致`);
  }

  // 只在 pnpm dev 加载目标，避免预览构建产物时把同源请求转发到开发设备。
  const host = command === 'serve' && !isPreview
    ? loadEnv(mode, process.cwd(), 'VITE_DEVICE_HOST').VITE_DEVICE_HOST?.trim()
    : '';
  const target = host ? new URL(host.includes('://') ? host : `http://${host}`) : null;
  if (target && (!['http:', 'https:'].includes(target.protocol) || target.pathname !== '/' || target.search || target.hash || target.username || target.password)) {
    throw new Error('VITE_DEVICE_HOST 仅支持 HTTP(S) 主机及可选端口，例如 http://127.0.0.1:8080');
  }

  return {
    plugins: [vue()],
    define: {
      __FIRMWARE_VERSION__: JSON.stringify(firmwareVersion),
      __MOCK_DEVICE__: command === 'serve' && !isPreview && !target,
      // 全站均使用 <script setup>，关闭 Options API 与生产 DevTools 裁剪内嵌体积。
      __VUE_OPTIONS_API__: false,
      __VUE_PROD_DEVTOOLS__: false,
    },
    server: {
      proxy: target ? { '/api': { target: target.origin, changeOrigin: true } } : undefined,
    },
    base: '/',
    build: {
      outDir: 'dist',
      emptyOutDir: true,
      assetsInlineLimit: 4096,
      // 关闭 sourcemap，避免大体积调试映射打进 ESP32 Flash
      sourcemap: false,
      cssCodeSplit: false,
      rollupOptions: {
        output: {
          // 携带短哈希，确保固件升级后手机浏览器不会复用旧版 JS/CSS 缓存
          entryFileNames: 'assets/app-[hash].js',
          chunkFileNames: 'assets/[name]-[hash].js',
          assetFileNames: 'assets/[name]-[hash][extname]',
        },
      },
    },
  };
});

/**
 * 功能：离线执行前端定时息屏调度纯函数、API 校验与 Vue 组件交互测试。
 * 用法：node --test tests/ui_screen_off.cjs
 */
const test = require('node:test');
const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');
const { compile, mount, text, nodes, flush, reactive, nextTick } = require('./vue_fixture.cjs');

const uiTokens = compile('generated/uiTokens.ts');
const appearance = compile('utils/appearance.ts', {
  '../generated/uiTokens': uiTokens,
});
const mockData = compile('services/mockData.ts', {
  '../generated/uiTokens': uiTokens,
}, { __FIRMWARE_VERSION__: '2.0.0-test' });

function makeConfig(overrides = {}) {
  return {
    ...mockData.DEFAULT_UI_CONFIG,
    ...overrides,
  };
}

test('前端定时息屏默认配置与区间边界（23:00-07:00、13:00-14:00、00:00 起止、同刻、开关）', () => {
  assert.equal(mockData.DEFAULT_UI_CONFIG.screenOffEnabled, false);
  assert.equal(mockData.DEFAULT_UI_CONFIG.screenOffStartMinutes, 1380);
  assert.equal(mockData.DEFAULT_UI_CONFIG.screenOffEndMinutes, 420);

  // 23:00-07:00 跨午夜
  const overnight = makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 1380, screenOffEndMinutes: 420 });
  assert.equal(appearance.isScreenOffActive(overnight, true, 1379, false), false);
  assert.equal(appearance.isScreenOffActive(overnight, true, 1380, false), true);
  assert.equal(appearance.isScreenOffActive(overnight, true, 0, false), true);
  assert.equal(appearance.isScreenOffActive(overnight, true, 419, false), true);
  assert.equal(appearance.isScreenOffActive(overnight, true, 420, false), false);

  // 13:00-14:00 同日
  const daytime = makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 780, screenOffEndMinutes: 840 });
  assert.equal(appearance.isScreenOffActive(daytime, true, 779, false), false);
  assert.equal(appearance.isScreenOffActive(daytime, true, 780, false), true);
  assert.equal(appearance.isScreenOffActive(daytime, true, 839, false), true);
  assert.equal(appearance.isScreenOffActive(daytime, true, 840, false), false);

  // 00:00 起止
  const fromZero = makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 0, screenOffEndMinutes: 360 });
  assert.equal(appearance.isScreenOffActive(fromZero, true, 1439, false), false);
  assert.equal(appearance.isScreenOffActive(fromZero, true, 0, false), true);
  assert.equal(appearance.isScreenOffActive(fromZero, true, 359, false), true);
  assert.equal(appearance.isScreenOffActive(fromZero, true, 360, false), false);

  const toZero = makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 1320, screenOffEndMinutes: 0 });
  assert.equal(appearance.isScreenOffActive(toZero, true, 1319, false), false);
  assert.equal(appearance.isScreenOffActive(toZero, true, 1320, false), true);
  assert.equal(appearance.isScreenOffActive(toZero, true, 1439, false), true);
  assert.equal(appearance.isScreenOffActive(toZero, true, 0, false), false);

  // 开关关闭、未校时、起止同刻、试看覆盖
  assert.equal(appearance.isScreenOffActive(makeConfig({ screenOffEnabled: false }), true, 1380, false), false);
  assert.equal(appearance.isScreenOffActive(overnight, false, 1380, false), false);
  assert.equal(appearance.isScreenOffActive(makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 600, screenOffEndMinutes: 600 }), true, 600, false), false);
  assert.equal(appearance.isScreenOffActive(overnight, true, 1380, true), false);
});

test('亮度换算：息屏返回 0 且不破坏正常最小亮度下限，空时间不转为 00:00', () => {
  const cfg = makeConfig({ autoBrightness: true, dayBrightness: 900, nightBrightness: 260, screenOffEnabled: true });
  assert.equal(appearance.resolveAppliedBrightness(cfg, 'dark', false, null, true), 0);
  assert.equal(appearance.resolveAppliedBrightness(cfg, 'dark', false, null, false), 260);
  assert.equal(appearance.resolveAppliedBrightness(cfg, 'light', false, null, false), 900);
  assert.equal(appearance.resolveAppliedBrightness({ ...cfg, autoBrightness: false }, 'dark', false, null, true), 0);
  assert.equal(appearance.resolveAppliedBrightness({ ...cfg, autoBrightness: false }, 'dark', false, null, false), 900);
  assert.equal(appearance.resolveAppliedBrightness(cfg, 'dark', true, 10, true), 40);

  assert.equal(appearance.brightnessToPercent(0), 0);
  assert.equal(appearance.brightnessToPercent(40), Math.round((40 / 1023) * 100));
  assert.equal(appearance.brightnessToPercent(10), Math.round((40 / 1023) * 100));

  assert.equal(appearance.parseTimeStringToMinutes(''), null);
  assert.equal(appearance.parseTimeStringToMinutes('00:00'), 0);
  assert.equal(appearance.parseTimeStringToMinutes('23:59'), 1439);
  assert.equal(appearance.parseTimeStringToMinutes('24:00'), null);
});

test('deviceApi：真实请求失败不伪装模拟成功，非法息屏配置被拒绝', async () => {
  const ts = require('../web/node_modules/typescript');
  let failResponse = { ok: false, status: 500, json: async () => ({ error: 'ui_save_failed' }) };
  const raw = readFileSync(resolve(__dirname, '../web/src/services/deviceApi.ts'), 'utf8')
    .replaceAll('import.meta.env.DEV', 'false');
  const code = ts.transpileModule(raw, { compilerOptions: { target: ts.ScriptTarget.ES2022, module: ts.ModuleKind.CommonJS } }).outputText;
  const api = {};
  const deps = {
    './deviceRequest.ts': { deviceRequest: async () => failResponse },
    '../utils/appearance': appearance,
    './mockData': mockData,
  };
  new Function('exports', 'require', '__MOCK_DEVICE__', 'window', code)(
    api,
    name => deps[name],
    false,
    { location: { search: '' } },
  );

  await assert.rejects(() => api.saveUiConfig(makeConfig(), false), /保存失败|ui_save_failed|写入/);

  failResponse = { ok: false, status: 400, json: async () => ({ error: 'invalid_screen_off_schedule' }) };
  await assert.rejects(() => api.saveUiConfig(makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 600, screenOffEndMinutes: 600 }), false), /息屏|无效/);

  // 模拟模式下同样拒绝非法同刻、越界与非法类型
  await assert.rejects(() => api.saveUiConfig(makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 600, screenOffEndMinutes: 600 }), true), /相同|无效/);
  await assert.rejects(() => api.saveUiConfig(makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 1500, screenOffEndMinutes: 420 }), true), /有效|无效/);
  await assert.rejects(() => api.saveUiConfig(makeConfig({ screenOffEnabled: 'yes' }), true), /无效/);
  await assert.rejects(() => api.saveUiConfig(makeConfig({ screenOffEnabled: true, screenOffStartMinutes: '1380' }), true), /有效|无效/);
  await assert.rejects(() => api.saveUiConfig(makeConfig({ screenOffEnabled: true, screenOffEndMinutes: 12.5 }), true), /有效|无效/);
});

test('AppearanceView：清空时间不转 00:00、同刻阻止保存、跨日标记次日、关闭保留时间、息屏占位可试看', async () => {
  const savedEvents = [];
  const previewEvents = [];
  const props = reactive({
    draft: makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 1380, screenOffEndMinutes: 420 }),
    dirty: true,
    busy: false,
    offline: false,
    previewData: { theme: 'dark', timeSynced: true, hour: 23, minute: 30, second: 0, month: 1, day: 1, weekday: 1, uptimeSeconds: 100, showSeconds: true, use24Hour: true, locationText: '', ipText: '', wifiConnected: true, apMode: false, tfMounted: false, weatherValid: false, weatherIcon: 'pending', outdoorTempC: null, weatherText: '', weatherSubText: '', sensorValid: false, sensorModel: '', indoorHumidityPct: null, indoorTempC: null, indoorPressureKpa: null, forecast: [] },
    runtime: { resolvedTheme: 'dark', timeSynced: true, currentMinutes: 1410, appliedBrightness: 0, previewActive: false, previewRemainingSeconds: 0, screenOff: true },
    appliedBrightness: 0,
    screenOff: true,
    feedbackText: '',
    feedbackError: false,
    'onUpdate:draft': (v) => { props.draft = v; },
    onSave: () => { savedEvents.push(props.draft); },
    onReset: () => {},
    onPreviewDevice: (theme) => { previewEvents.push(theme); },
  });

  const ClockScreenPreviewStub = { name: 'ClockScreenPreview', props: ['data', 'brightnessPercent'], render: () => 'CLOCK_PREVIEW_RENDERED' };
  const view = mount('views/AppearanceView', props, {
    '../../generated/uiTokens': uiTokens,
    '../../utils/appearance': appearance,
    '../preview/ClockScreenPreview.vue': { default: ClockScreenPreviewStub },
  });

  // 息屏时显示“已息屏”、跨日标记“次日”、提示“真机试看可临时亮屏 30 秒”，且不渲染普通预览组件
  assert.match(view.text(), /已息屏/);
  assert.match(view.text(), /次日/);
  assert.match(view.text(), /真机试看可临时亮屏 30 秒/);
  assert.doesNotMatch(view.text(), /CLOCK_PREVIEW_RENDERED/);

  // 息屏状态下仍可点击真机试看
  const previewBtn = nodes(view.root).find(el => el.tag === 'button' && text(el).includes('真机试看浅色'));
  assert.ok(previewBtn && !previewBtn.props.disabled);
  previewBtn.props.onClick();
  assert.deepEqual(previewEvents, ['light']);

  // 清空息屏时间不得转为 00:00，并阻止保存
  const timeInputs = nodes(view.root).filter(el => el.tag === 'input' && el.props.type === 'time');
  // 前两个是浅/深切换时间，后两个是息屏/亮屏时间
  assert.equal(timeInputs.length, 4);
  const offStartInput = timeInputs[2];
  const offEndInput = timeInputs[3];
  const triggerInput = (el, val) => {
    if (el.props.onInput) el.props.onInput({ target: { value: val } });
    if (el.props.onChange) el.props.onChange({ target: { value: val } });
  };

  triggerInput(offStartInput, '');
  await nextTick();
  assert.equal(props.draft.screenOffStartMinutes, 1380, '清空时间不应把草稿改成 00:00');
  const saveBtn = nodes(view.root).find(el => el.tag === 'button' && el.props.class && String(el.props.class).includes('primary-btn'));
  assert.ok(saveBtn.props.disabled, '空时间时必须禁用保存');

  // 清空 start 后修改 end，不得把已清空的 start 回填成旧值，保存仍须保持禁用
  triggerInput(offEndInput, '06:30');
  await nextTick();
  assert.equal(offStartInput.props.value, '', '修改亮屏时间不能回填已清空的息屏时间');
  assert.ok(saveBtn.props.disabled, '息屏时间仍为空时必须继续禁用保存');

  // 填入与亮屏时间相同的 06:30，应提示并阻止保存
  triggerInput(offStartInput, '06:30');
  await nextTick();
  assert.ok(saveBtn.props.disabled, '启用且起止相同时必须阻止保存');
  assert.match(view.text(), /不能相同|相同/);

  // 同刻状态下关闭开关应解除禁用（允许用户关闭定时息屏）
  const switches = nodes(view.root).filter(el => el.tag === 'button' && el.props.role === 'switch');
  const screenOffSwitch = switches.find(el => el.props['aria-label'] === '定时息屏');
  assert.ok(screenOffSwitch, '应有 aria-label="定时息屏" 的开关按钮');
  screenOffSwitch.props.onClick();
  await nextTick();
  assert.equal(props.draft.screenOffEnabled, false);
  assert.equal(saveBtn.props.disabled, false);

  // 重新开启并改为同日 13:00-14:00：不再显示“次日”，恢复可保存
  screenOffSwitch.props.onClick();
  await nextTick();
  const reopenedInputs = nodes(view.root).filter(el => el.tag === 'input' && el.props.type === 'time');
  triggerInput(reopenedInputs[2], '13:00');
  await nextTick();
  triggerInput(reopenedInputs[3], '14:00');
  await nextTick();
  assert.equal(props.draft.screenOffStartMinutes, 780);
  assert.equal(props.draft.screenOffEndMinutes, 840);
  assert.doesNotMatch(view.text(), /次日/);
  assert.equal(saveBtn.props.disabled, false);

  // 关闭定时息屏后仍保留上次有效时间 13:00-14:00
  screenOffSwitch.props.onClick();
  await nextTick();
  assert.equal(props.draft.screenOffEnabled, false);
  assert.equal(props.draft.screenOffStartMinutes, 780);
  assert.equal(props.draft.screenOffEndMinutes, 840);
});

test('OverviewView：息屏时按已保存状态显示“已息屏”和 0% 进度条', () => {
  const monitor = compile('utils/monitor.ts');
  const props = reactive({
    previewData: { theme: 'dark', timeSynced: true, hour: 23, minute: 30, second: 0, month: 1, day: 1, weekday: 1, uptimeSeconds: 100, showSeconds: true, use24Hour: true, locationText: '', ipText: '', wifiConnected: true, apMode: false, tfMounted: false, weatherValid: false, weatherIcon: 'pending', outdoorTempC: null, weatherText: '', weatherSubText: '', sensorValid: false, sensorModel: '', indoorHumidityPct: null, indoorTempC: null, indoorPressureKpa: null, forecast: [] },
    systemInfo: { firmwareVersion: '2.0.0', chipModel: 'ESP32', cpuMHz: 240, cpuLoadPct: 10, heapBytes: 320000, freeHeapBytes: 180000, wifiConnected: true, wifiRssi: -55, ipAddress: '192.0.2.100', uptimeSeconds: 100 },
    config: makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 1380, screenOffEndMinutes: 420 }),
    runtime: { resolvedTheme: 'dark', timeSynced: true, currentMinutes: 1410, appliedBrightness: 0, previewActive: false, previewRemainingSeconds: 0, screenOff: true },
    appliedBrightness: 0,
    screenOff: true,
    busy: false,
    offline: false,
    demo: false,
  });
  const view = mount('views/OverviewView', props, {
    '../../utils/appearance': appearance,
    '../../utils/monitor': monitor,
    '../preview/ClockScreenPreview.vue': { default: { props: ['data', 'brightnessPercent'], render: () => 'CLOCK_PREVIEW_RENDERED' } },
  });
  assert.match(view.text(), /已息屏/);
  assert.doesNotMatch(view.text(), /CLOCK_PREVIEW_RENDERED/);
  const bar = nodes(view.root).find(el => el.props.class === 'level');
  assert.equal(bar.children[0].props.style.width, '0%');
});

test('App.vue：草稿/已保存分离、设备时间推进、试看发送非零亮度与边界重算、旧响应不覆盖新操作', async () => {
  const ts = require('../web/node_modules/typescript');
  const { parse } = require('../web/node_modules/vue/compiler-sfc');
  const { ref, computed, watch } = require('../web/node_modules/vue');
  const indoor = compile('utils/indoor.ts');

  const source = parse(readFileSync(resolve(__dirname, '../web/src/App.vue'), 'utf8')).descriptor.scriptSetup.content;
  const js = ts.transpileModule(source, { compilerOptions: { target: ts.ScriptTarget.ES2022, module: ts.ModuleKind.CommonJS } }).outputText;

  let mountFn, tickFn;
  let deviceConfig = makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 1380, screenOffEndMinutes: 420, dayBrightness: 900, nightBrightness: 260 });
  let deviceMinutes = 1379; // 22:59
  let previewReq = [];
  let failNextSave = false;
  let slowUiResolve = null;
  let uiReadCount = 0;

  const bindings = {
    watch, computed, ref,
    onMounted: fn => { mountFn = fn; },
    onUnmounted: () => {},
    document: { hidden: false, addEventListener() {}, removeEventListener() {} },
    window: {
      setInterval: fn => { tickFn = fn; return 1; },
      clearInterval: () => {},
      setTimeout: () => 1,
      clearTimeout: () => {},
    },
    otaUploading: false,
    DEFAULT_UI_CONFIG: mockData.DEFAULT_UI_CONFIG,
    DEMO_NETWORK: mockData.DEMO_NETWORK,
    getWeatherPreset: mockData.getWeatherPreset,
    shouldUseScenarioToolbar: () => false,
    ...appearance,
    ...indoor,
    loadSystemInfo: async () => ({ data: { uptimeSeconds: 100, sensor: { detected: false }, tfCard: { mounted: false } }, isMock: false }),
    loadUiConfig: async () => {
      uiReadCount++;
      if (slowUiResolve === 'arm') {
        const snapshotCfg = { ...deviceConfig, screenOffStartMinutes: 1320 };
        const snapshotMin = deviceMinutes;
        return await new Promise(r => {
          slowUiResolve = () => r({
            data: {
              config: snapshotCfg,
              runtime: { resolvedTheme: 'dark', timeSynced: true, currentMinutes: snapshotMin, appliedBrightness: 260, previewActive: false, previewRemainingSeconds: 0, screenOff: false },
            },
            isMock: false,
          });
        });
      }
      const screenOff = appearance.isScreenOffActive(deviceConfig, true, deviceMinutes, false);
      const theme = appearance.resolveEffectiveTheme(deviceConfig, true, deviceMinutes, false, 'dark');
      const bl = appearance.resolveAppliedBrightness(deviceConfig, theme, false, null, screenOff);
      return {
        data: {
          config: { ...deviceConfig },
          runtime: { resolvedTheme: theme, timeSynced: true, currentMinutes: deviceMinutes, appliedBrightness: bl, previewActive: false, previewRemainingSeconds: 0, screenOff },
        },
        isMock: false,
      };
    },
    saveUiConfig: async (cfg) => {
      if (failNextSave) {
        failNextSave = false;
        throw new Error('设备写入配置失败，请稍后重试');
      }
      deviceConfig = { ...cfg };
      const screenOff = appearance.isScreenOffActive(deviceConfig, true, deviceMinutes, false);
      const theme = appearance.resolveEffectiveTheme(deviceConfig, true, deviceMinutes, false, 'dark');
      const bl = appearance.resolveAppliedBrightness(deviceConfig, theme, false, null, screenOff);
      return {
        data: {
          config: { ...deviceConfig },
          runtime: { resolvedTheme: theme, timeSynced: true, currentMinutes: deviceMinutes, appliedBrightness: bl, previewActive: false, previewRemainingSeconds: 0, screenOff },
        },
        isMock: false,
      };
    },
    sendUiPreview: async (payload) => {
      previewReq.push(payload);
      const active = payload.theme !== null;
      const screenOff = appearance.isScreenOffActive(deviceConfig, true, deviceMinutes, active);
      const theme = active ? payload.theme : appearance.resolveEffectiveTheme(deviceConfig, true, deviceMinutes, false, 'dark');
      const bl = active ? payload.brightness : appearance.resolveAppliedBrightness(deviceConfig, theme, false, null, screenOff);
      return {
        data: {
          config: { ...deviceConfig },
          runtime: { resolvedTheme: theme, timeSynced: true, currentMinutes: deviceMinutes, appliedBrightness: bl, previewActive: active, previewRemainingSeconds: active ? 30 : 0, screenOff },
        },
        isMock: false,
      };
    },
    loadNetworkStatus: async () => ({ connected: true, timeSynced: true }),
    loadWeatherConfig: async () => ({ state: { valid: true } }),
    loadOtaStatus: async () => null,
    loadAlarmConfig: async () => null,
  };

  const env = { exports: {}, require: () => bindings, ...bindings };
  const app = Function(...Object.keys(env), js + '\nreturn { activeTab, savedConfig, draftConfig, isDirty, feedbackText, feedbackError, runtime, effectiveTimeSynced, effectiveMinutes, effectiveScreenOff, appliedBrightness, handleSaveConfig, handleDevicePreview, handleQuickMode, refreshUiState: typeof refreshUiState === "function" ? refreshUiState : null }')(...Object.values(env));

  await mountFn();
  // 22:59 未息屏
  assert.equal(app.effectiveMinutes.value, 1379);
  assert.equal(app.effectiveScreenOff.value, false);

  // 外观页编辑草稿把息屏起点改成 22:00：草稿预览息屏，但切回总览页按已保存配置仍亮屏
  app.activeTab.value = 'appearance';
  app.draftConfig.value = { ...app.draftConfig.value, screenOffStartMinutes: 1320 };
  assert.equal(app.effectiveScreenOff.value, true);
  assert.equal(app.appliedBrightness.value, 0);
  app.activeTab.value = 'overview';
  assert.equal(app.effectiveScreenOff.value, false);
  assert.equal(app.appliedBrightness.value, 260);

  // 推进 60 秒进入 23:00：不依赖浏览器时区，设备分钟推到 1380 并自动息屏
  for (let i = 0; i < 60; i++) tickFn();
  assert.equal(app.effectiveMinutes.value, 1380);
  assert.equal(app.effectiveScreenOff.value, true);
  assert.equal(app.appliedBrightness.value, 0);

  // 息屏期间触发真机试看浅色：必须发送正常目标亮度 900 而非 0，且当前不再息屏
  deviceMinutes = 1380;
  await app.handleDevicePreview('light');
  assert.equal(previewReq[0].brightness, 900);
  assert.equal(app.effectiveScreenOff.value, false);
  assert.equal(app.appliedBrightness.value, 900);

  // 试看 30 秒倒计时归零，仍在息屏区间（23:00）则自动恢复息屏
  for (let i = 0; i < 30; i++) tickFn();
  assert.equal(app.runtime.value.previewActive, false);
  assert.equal(app.effectiveScreenOff.value, true);
  assert.equal(app.appliedBrightness.value, 0);

  // 试看取消后仍在区间内（23:00）立即恢复息屏
  deviceMinutes = 1380;
  await app.handleDevicePreview('light');
  assert.equal(app.effectiveScreenOff.value, false);
  await app.handleDevicePreview(null);
  assert.equal(app.effectiveScreenOff.value, true);
  assert.equal(app.appliedBrightness.value, 0);

  // 试看中连续跨入息屏区间：22:59 启动试看，推进 40 秒仍处 22:59 再跨过边界验证不提前灭
  // 先校准设备时间为 22:59，推进 40 秒（处于 22:59:40），再启动 30 秒试看（模拟同一分钟内启动并跨过 23:00）
  deviceMinutes = 1379;
  await app.refreshUiState();
  for (let i = 0; i < 40; i++) tickFn();
  // 在不重置设备秒偏前模拟“22:59 启动、持续 30 秒跨入 23:00”：再推 20 秒设备到 23:00，期间 previewActive=true 不息屏
  app.runtime.value = { ...app.runtime.value, previewActive: true, previewRemainingSeconds: 30, resolvedTheme: 'light', appliedBrightness: 900, screenOff: false };
  for (let i = 0; i < 20; i++) tickFn();
  assert.equal(app.effectiveMinutes.value, 1380, '设备时间应自然推进跨入 23:00');
  assert.equal(app.runtime.value.previewActive, true, '试看中跨入 23:00 仍剩 10 秒');
  assert.equal(app.effectiveScreenOff.value, false, '试看中跨入息屏区间不得提前灭');
  for (let i = 0; i < 10; i++) tickFn();
  assert.equal(app.runtime.value.previewActive, false);
  assert.equal(app.effectiveScreenOff.value, true, '试看倒计时结束且在 23:00 应立即息屏');

  // 试看结束已跨出区间至 07:00 保持亮屏
  deviceMinutes = 419; // 06:59
  await app.handleDevicePreview('dark'); // 触发 30 秒试看并同步 06:59
  assert.equal(app.effectiveScreenOff.value, false);
  for (let i = 0; i < 60; i++) tickFn();
  assert.equal(app.effectiveMinutes.value, 420);
  assert.equal(app.effectiveScreenOff.value, false);
  assert.ok(app.appliedBrightness.value > 0);

  // 总览页快捷外观切换不得丢弃外观页未保存的息屏草稿
  app.activeTab.value = 'appearance';
  app.draftConfig.value = { ...app.savedConfig.value, screenOffStartMinutes: 1260 };
  app.activeTab.value = 'overview';
  await app.handleQuickMode('light');
  assert.equal(app.savedConfig.value.appearanceMode, 'light');
  assert.equal(app.draftConfig.value.screenOffStartMinutes, 1260, '快捷外观切换不能覆盖未保存息屏草稿');

  // 保存失败时保留草稿并显示错误提示
  app.activeTab.value = 'appearance';
  app.draftConfig.value = { ...app.savedConfig.value, screenOffStartMinutes: 1300 };
  failNextSave = true;
  await app.handleSaveConfig();
  assert.equal(app.feedbackError.value, true);
  assert.match(app.feedbackText.value, /写入配置失败/);
  assert.equal(app.draftConfig.value.screenOffStartMinutes, 1300, '保存失败须保留未保存草稿');
  assert.notEqual(app.savedConfig.value.screenOffStartMinutes, 1300);

  // 禁用息屏并保存后，在 23:00 立即亮屏
  deviceMinutes = 1380;
  app.activeTab.value = 'appearance';
  app.draftConfig.value = { ...app.savedConfig.value, screenOffEnabled: false };
  await app.handleSaveConfig();
  assert.equal(app.effectiveScreenOff.value, false);
  assert.ok(app.appliedBrightness.value > 0);

  // 干净草稿下外部配置变化时，refreshUiState 必须同步草稿而不误标为未保存更改
  assert.equal(app.isDirty.value, false);
  deviceConfig = { ...deviceConfig, screenOffStartMinutes: 1350 };
  await app.refreshUiState();
  assert.equal(app.savedConfig.value.screenOffStartMinutes, 1350);
  assert.equal(app.draftConfig.value.screenOffStartMinutes, 1350, '干净草稿应同步外部设备配置');
  assert.equal(app.isDirty.value, false, '干净草稿同步外部配置后不应误判为脏');

  // 自动刷新不覆盖未保存草稿，且迟到的旧刷新响应不能覆盖较新的保存结果
  assert.ok(app.refreshUiState, 'App.vue 应导出/定义受保护的 refreshUiState 逻辑');
  app.draftConfig.value = { ...app.savedConfig.value, screenOffEnabled: true, screenOffStartMinutes: 1200 };
  slowUiResolve = 'arm';
  const pendingRefresh = app.refreshUiState();
  await flush();
  await app.handleSaveConfig();
  assert.equal(app.savedConfig.value.screenOffStartMinutes, 1200);
  slowUiResolve();
  await pendingRefresh;
  assert.equal(app.savedConfig.value.screenOffStartMinutes, 1200, '迟到的旧响应不能覆盖新保存结果');
});

test('App.vue：未获取校时分钟前不因网络校时标记把 00:00 误判为已息屏，同步后再按设备分钟计算', async () => {
  const ts = require('../web/node_modules/typescript');
  const { parse } = require('../web/node_modules/vue/compiler-sfc');
  const { ref, computed, watch } = require('../web/node_modules/vue');
  const indoor = compile('utils/indoor.ts');

  const source = parse(readFileSync(resolve(__dirname, '../web/src/App.vue'), 'utf8')).descriptor.scriptSetup.content;
  const js = ts.transpileModule(source, { compilerOptions: { target: ts.ScriptTarget.ES2022, module: ts.ModuleKind.CommonJS } }).outputText;

  let mountFn;
  let uiCalls = 0;
  let uiSynced = false;
  const cfg = makeConfig({ screenOffEnabled: true, screenOffStartMinutes: 1380, screenOffEndMinutes: 420 });
  const bindings = {
    watch, computed, ref,
    onMounted: fn => { mountFn = fn; },
    onUnmounted: () => {},
    document: { hidden: false, addEventListener() {}, removeEventListener() {} },
    window: { setInterval: () => 1, clearInterval: () => {}, setTimeout: () => 1, clearTimeout: () => {} },
    otaUploading: false,
    DEFAULT_UI_CONFIG: mockData.DEFAULT_UI_CONFIG,
    DEMO_NETWORK: mockData.DEMO_NETWORK,
    getWeatherPreset: mockData.getWeatherPreset,
    shouldUseScenarioToolbar: () => false,
    ...appearance,
    ...indoor,
    loadSystemInfo: async () => ({ data: { uptimeSeconds: 10, sensor: { detected: false }, tfCard: { mounted: false } }, isMock: false }),
    loadUiConfig: async () => {
      uiCalls += 1;
      if (!uiSynced) {
        return {
          data: {
            config: { ...cfg },
            runtime: { resolvedTheme: 'dark', timeSynced: false, currentMinutes: 0, appliedBrightness: 260, previewActive: false, previewRemainingSeconds: 0, screenOff: false },
          },
          isMock: false,
        };
      }
      return {
        data: {
          config: { ...cfg },
          runtime: { resolvedTheme: 'light', timeSynced: true, currentMinutes: 720, appliedBrightness: 1000, previewActive: false, previewRemainingSeconds: 0, screenOff: false },
        },
        isMock: false,
      };
    },
    // /api/network/status 返回已校时，而之前读到的 /api/ui/config 仍为未校时（00:00）
    loadNetworkStatus: async () => ({ connected: true, timeSynced: true }),
    loadWeatherConfig: async () => ({ state: { valid: true } }),
    loadOtaStatus: async () => null,
    loadAlarmConfig: async () => null,
    saveUiConfig: async (c) => ({ data: { config: c, runtime: {} }, isMock: false }),
    sendUiPreview: async () => ({ data: { config: cfg, runtime: {} }, isMock: false }),
  };

  const env = { exports: {}, require: () => bindings, ...bindings };
  const app = Function(...Object.keys(env), js + '\nreturn { effectiveTimeSynced, effectiveMinutes, effectiveScreenOff, appliedBrightness, refreshUiState }')(...Object.values(env));

  await mountFn();
  // 在未拿到带 timeSynced=true 的 runtime 分钟前，不能把 00:00 误判成已息屏
  assert.equal(app.effectiveTimeSynced.value, false);
  assert.equal(app.effectiveScreenOff.value, false);
  assert.ok(app.appliedBrightness.value > 0);
  // 检测到网络已校时但设备时钟未同步时，应主动触发一次 refreshUiState 获取真实分钟
  assert.ok(uiCalls >= 2, '网络状态已校时且 UI 运行态未校时时应主动补读 /api/ui/config');

  uiSynced = true;
  await app.refreshUiState();
  assert.equal(app.effectiveTimeSynced.value, true);
  assert.equal(app.effectiveMinutes.value, 720);
  assert.equal(app.effectiveScreenOff.value, false);
});

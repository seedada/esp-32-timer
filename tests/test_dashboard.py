"""离线运行后台组件的真实 setup 逻辑。无参数，示例：python -X utf8 tests/test_dashboard.py。"""
from pathlib import Path
import subprocess


def test_dashboard():
    # 不启动代理。仅替换设备请求和计时器，让 3 秒轮询、请求失败和恢复可重复触发。
    subprocess.run(['node', '--experimental-strip-types', '--input-type=module', '-e', r'''
import { readFileSync } from 'node:fs';
import { parse } from 'vue/compiler-sfc';
import { ref, computed } from 'vue';
import ts from 'typescript';
import assert from 'node:assert/strict';
import * as indoor from './src/utils/indoor.ts';

// file 为组件相对路径，bindings 提供浏览器或服务依赖，names 选取可观察结果。
// 例如 setup('App.vue', api, 'systemInfo') 不会加载真实的联网模块。
function setup(file, bindings, names) {
  const source = parse(readFileSync('src/' + file, 'utf8')).descriptor.scriptSetup.content;
  const js = ts.transpileModule(source, {compilerOptions:{target:ts.ScriptTarget.ES2022, module:ts.ModuleKind.CommonJS}}).outputText;
  const env = {exports:{}, require:()=>({computed, ref, ...indoor, ...bindings}), ...bindings};
  return Function(...Object.keys(env), js + '\nreturn {' + names + '}')(...Object.values(env));
}

// 每个用例单独挂载，避免上一轮的配置、失败次数或未完成请求影响下一轮。
async function dashboard(initFails) {
  let mount, tick, down = false, uptime = 80;
  const writes = [];
  const app = setup('App.vue', {
    onMounted: fn => mount = fn, onUnmounted: () => {}, document:{hidden:false},
    window:{setInterval: fn => {tick = fn; return 1}}, otaUploading:false,
    DEFAULT_UI_CONFIG:{brightness:50}, shouldUseScenarioToolbar:()=>false,
    loadSystemInfo: async () => {
      if (down) throw Error('断线');
      return {data:{uptimeSeconds:uptime, sensor:{temperatureC:10.1}}, isMock:false};
    },
    loadUiConfig: async () => {
      if (initFails) throw Error('配置超时');
      return {data:{config:{brightness:87}, runtime:{}}, isMock:false};
    },
    loadNetworkStatus:async()=>({connected:false}), loadWeatherConfig:async()=>({}),
    loadOtaStatus:async()=>null, loadAlarmConfig:async()=>null,
    saveUiConfig:async config=>{writes.push(config);return {data:{config,runtime:{}}}},
    sendUiPreview:async()=>{writes.push('preview');return {data:{runtime:{}}}},
  }, 'handleQuickMode,handleSaveConfig,handleDevicePreview,systemInfo,errorMessage,liveUptimeOffset,offline:typeof offline === "undefined" ? null : offline');
  await mount();
  return {app,writes, fail:()=>down=true, recover:()=>{down=initFails=false;uptime=100},
    async poll(){for(let i=0;i<3;i++) tick(); await new Promise(setImmediate)}};
}

const failures=[];
async function check(label, run) {
  try {await run()} catch(e) {failures.push(label + ': ' + e.stack)}
}
await check('配置尚未读回时禁止写入，重试后沿用设备亮度',async()=>{
  const d=await dashboard(true);
  await d.poll();
  await d.app.handleQuickMode('dark'); await d.app.handleSaveConfig(); await d.app.handleDevicePreview(null);
  assert.deepEqual(d.writes,[]);
  assert.equal(d.app.systemInfo.value,null);
  d.recover(); await d.poll();
  assert.equal(d.app.errorMessage.value,'');
  await d.app.handleQuickMode('dark');
  assert.deepEqual(d.writes,[{brightness:87,appearanceMode:'dark'}]);
});
await check('断线冻结运行时间，保留上次数据，恢复后重新校准',async()=>{
  const d=await dashboard(false);
  d.fail(); await d.poll();
  assert.equal(d.app.offline.value,false);
  await d.poll();
  assert.equal(d.app.offline.value,true);
  await d.app.handleQuickMode('dark');
  assert.deepEqual(d.writes,[]);
  const frozen=d.app.liveUptimeOffset.value;
  await d.poll();
  assert.equal(d.app.liveUptimeOffset.value,frozen);
  assert.equal(d.app.offline.value,true);
  assert.equal(d.app.systemInfo.value.sensor.temperatureC,10.1);
  d.recover(); await d.poll();
  assert.equal(d.app.offline.value,false);
  assert.equal(d.app.liveUptimeOffset.value,0);
  assert.equal(d.app.systemInfo.value.uptimeSeconds,100);
});
await check('预览与实体屏单精度舍入一致，原始气压不变',async()=>{
  for(const [p,expected] of [[101.35,'101.4'],[101.8499985,'101.9'],[101.3499,'101.3'],[101.42,'101.4'],[100,'100.0']]) {
    const data=indoor.indoorSnapshot({detected:true,temperatureC:10.1,pressureKpa:p},true);
    const view=setup('components/preview/ClockScreenPreview.vue',{defineProps:()=>({data}),withDefaults:x=>x},'indoorText');
    assert.equal(view.indoorText.value,`10.1°C  ${expected} kPa`);
    assert.equal(data.indoorPressureKpa,p);
  }
});
assert.equal(failures.length,0,failures.join('\n'));
'''], cwd=Path(__file__).resolve().parents[1] / 'web', check=True)
    print('PASS: 后台配置保护、离线恢复与气压预览')


if __name__ == '__main__':
    test_dashboard()

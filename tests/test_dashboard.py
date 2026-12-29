"""离线运行后台组件的真实 setup 逻辑。无参数，示例：python -X utf8 tests/test_dashboard.py。"""
from pathlib import Path
import subprocess


def test_dashboard():
    subprocess.run(['node', '--test', 'tests/device_requests.cjs'], cwd=Path(__file__).resolve().parents[1], check=True)
    # 不启动代理。仅替换设备请求和计时器，让 3 秒轮询、请求失败和恢复可重复触发。
    subprocess.run(['node', '--experimental-strip-types', '--input-type=module', '-e', r'''
import { readFileSync } from 'node:fs';
import { parse } from 'vue/compiler-sfc';
import { ref, computed, watch, reactive } from 'vue';
import * as alarms from './src/services/alarmApi.ts';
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
async function dashboard(initFails, services = {}) {
  let mount, tick, down = false, uptime = 80;
  const writes = [], timers = new Map();
  let timerId = 0;
  const app = setup('App.vue', {
    watch, onMounted: fn => mount = fn, onUnmounted: () => {}, document:{hidden:false,addEventListener(){}},
    window:{setInterval: fn => {tick = fn; return 1},
      setTimeout(fn,ms){timers.set(++timerId,{fn,ms});return timerId}, clearTimeout:id=>timers.delete(id)}, otaUploading:false,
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
    ...services,
  }, 'weatherData,networkStatus,settingsMessage,activeTab,alarmConfig,handleSaveAlarm,handleQuickMode,handleSaveConfig,handleDevicePreview,systemInfo,errorMessage,liveUptimeOffset,offline:typeof offline === "undefined" ? null : offline');
  await mount();
  return {app,writes,timers, fail:()=>down=true, recover:()=>{down=initFails=false;uptime=100},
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
await check('系统未响应不继续排队加载配置，恢复后同步网络天气但不重置外观', async()=>{
  let up=false, network=0, weather=0, ui=0;
  const d=await dashboard(false,{
    loadSystemInfo:async()=>{if(!up)throw Error('设备忙'); return {data:{},isMock:false}},
    loadNetworkStatus:async()=>{network++;return {connected:false}},
    loadWeatherConfig:async()=>{weather++;return {state:{valid:true}}},
    loadUiConfig:async()=>{ui++; return {data:{config:{},runtime:{}},isMock:false}},
  });
  assert.deepEqual([network,weather,ui],[0,0,0]);
  up=true; await d.poll();
  up=false; await d.poll(); await d.poll();
  assert.equal(d.app.offline.value,true);
  up=true; await d.poll(); await d.poll();
  assert.deepEqual([network,weather,ui],[2,2,1]);
});
// reconnect 为真时同时模拟系统连续两次超时，覆盖整机重连和单接口恢复两条路径。
for (const reconnect of [false,true]) await check(`网络恢复后只启动一次天气轮询，整机离线=${reconnect}`,async()=>{
  let up=false, ready=false;
  const d=await dashboard(false,{
    loadNetworkStatus:async()=>{if(!up)throw Error('网络超时');return {connected:true}},
    loadWeatherConfig:async()=>({state:{valid:ready,loading:!ready,updatedEpoch:ready?2:1,lastError:''}}),
  });
  assert.equal(d.timers.size,0);
  if(reconnect){d.fail();await d.poll();await d.poll();d.recover()}
  up=true;await d.poll();await d.poll();
  assert.equal(d.timers.size,1);
  const [id,timer]=[...d.timers][0];d.timers.delete(id);
  ready=true;await timer.fn();
  assert.equal(d.app.weatherData.value.state.updatedEpoch,2);
});
await check('配置分别报错，恢复后仅重试缺项并清除错误',async()=>{
  let net=0, wx=0;
  const d=await dashboard(false,{
    loadNetworkStatus:async()=>{if(++net<3)throw Error('网络超时');return {connected:true}},
    loadWeatherConfig:async()=>{if(++wx<4)throw Error('天气超时');return {state:{valid:true}}},
  });
  await d.poll();assert.equal(d.app.offline.value,false);
  d.app.activeTab.value='network';assert.match(d.app.settingsMessage.value,/网络超时.*重试/);
  await d.poll();assert.equal(d.app.settingsMessage.value,'');
  d.app.activeTab.value='weather';assert.match(d.app.settingsMessage.value,/天气超时.*重试/);
  await d.poll();assert.equal(d.app.settingsMessage.value,'');
  assert.deepEqual([net,wx],[3,4]);assert.ok(d.app.weatherData.value.state.valid);
});
await check('预览与实体屏单精度舍入一致，原始气压不变',async()=>{
  for(const [p,expected] of [[101.35,'101.4'],[101.8499985,'101.9'],[101.3499,'101.3'],[101.42,'101.4'],[100,'100.0']]) {
    const data=indoor.indoorSnapshot({detected:true,temperatureC:10.1,pressureKpa:p},true);
    const view=setup('components/preview/ClockScreenPreview.vue',{defineProps:()=>({data}),withDefaults:x=>x},'indoorText');
    assert.equal(view.indoorText.value,`10.1°C  ${expected} kPa`);
    assert.equal(data.indoorPressureKpa,p);
  }
});
// fire() 只改模拟设备，不触碰页面副本；例如先 fire() 再 poll() 模拟错过整段响铃。
const cfg=(await alarms.loadAlarmConfig(true)).config;
cfg.alarms=[{hour:7,minute:30,enabled:true,daysMask:0},{hour:8,minute:0,enabled:true,daysMask:31}];
const fire=()=>alarms.saveAlarmConfig({...cfg,alarms:[{...cfg.alarms[0],enabled:false},cfg.alarms[1]]},true);
async function alarmPage(){
  await alarms.saveAlarmConfig(cfg,true);
  const d=await dashboard(false,{...alarms,loadSystemInfo:async()=>({data:{},isMock:true})});
  d.app.activeTab.value='alarm'; await new Promise(setImmediate);
  return d;
}
await check('长开页面错过响铃仍同步，重复项不受影响',async()=>{
  const d=await alarmPage();
  await fire(); await d.poll();
  assert.deepEqual(d.app.alarmConfig.value.alarms.map(a=>a.enabled),[false,true]);
});
await check('两次轮询之间保存报时不应重启已响闹钟',async()=>{
  const d=await alarmPage(); await fire();
  await d.app.handleSaveAlarm({...d.app.alarmConfig.value,chimeEnabled:true});
  assert.equal((await alarms.loadAlarmConfig(true)).config.alarms[0].enabled,false);
});
await check('提交旧列表时先同步，重试保存不再开启已响记录',async()=>{
  const d=await alarmPage(); await fire();
  const removeLast=()=>d.app.handleSaveAlarm({...d.app.alarmConfig.value,alarms:d.app.alarmConfig.value.alarms.slice(0,1)});
  await removeLast();
  assert.deepEqual(d.app.alarmConfig.value.alarms.map(a=>a.enabled),[false,true]);
  await removeLast();
  assert.deepEqual((await alarms.loadAlarmConfig(true)).config.alarms.map(a=>a.enabled),[false]);
});
await check('后台暂停、回到前台立即同步，慢响应不能覆盖保存',async()=>{
  let visible,release,slow=false;
  const document={hidden:false,addEventListener:(name,fn)=>{if(name==='visibilitychange') visible=fn}};
  await alarms.saveAlarmConfig(cfg,true);
  const d=await dashboard(false,{...alarms,document,loadSystemInfo:async()=>({data:{},isMock:true}),
    async loadAlarmConfig(mock){const snapshot=await alarms.loadAlarmConfig(mock);
      if(slow) await new Promise(resolve=>release=resolve); return snapshot;}});
  document.hidden=true; await fire(); await d.poll();
  assert.equal(d.app.alarmConfig.value.alarms[0].enabled,true);
  document.hidden=false; await visible();
  assert.equal(d.app.alarmConfig.value.alarms[0].enabled,false);
  slow=true; const pending=visible(); await new Promise(setImmediate);
  await d.app.handleSaveAlarm({...d.app.alarmConfig.value,chimeEnabled:true});
  release(); await pending; assert.equal(d.app.alarmConfig.value.chimeEnabled,true);
});
await check('编辑中触发只同步开关，保留草稿和弹窗',async()=>{
  const props=reactive({config:structuredClone(cfg),busy:false});
  const view=setup('components/device/AlarmBuzzerCard.vue',{watch,defineProps:()=>props,defineEmits:()=>()=>{}},'edit,dialog,time,enabled');
  let open=false;
  view.dialog.value={showModal(){open=true},close(){open=false}};
  view.edit(0); view.time.value='09:15';
  props.config=(await fire()).config; await new Promise(setImmediate);
  assert.equal(open,true); assert.equal(view.time.value,'09:15'); assert.equal(view.enabled.value,false);
});
assert.equal(failures.length,0,failures.join('\n'));
'''], cwd=Path(__file__).resolve().parents[1] / 'web', check=True)
    print('PASS: 后台配置保护、离线恢复、气压预览与一次性闹钟同步（轮询、前台恢复、保存竞争、编辑草稿）')


if __name__ == '__main__':
    test_dashboard()

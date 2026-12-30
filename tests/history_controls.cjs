/** 离线运行真实模板事件。无参数，例：node tests/history_controls.cjs。 */
const assert = require('node:assert/strict');
const test = require('node:test');
const { compile, mount, flush, reactive, nextTick } = require('./vue_fixture.cjs');

/** tfCard 模拟系统轮询结果，api 控制异步返回次序。例：device(null, api) 模拟初始化未完成。 */
function device(tfCard, api, isMock = false) {
  const info = { storage: {}, display: {}, sensor: { temperatureC: null, pressureKpa: null, scannedAddresses: [] }, tfCard };
  const props = reactive({ info: tfCard ? info : null, otaStatus: null, isMock });
  return { props, info, ...mount('views/DeviceView', props, {
    '../../services/historyApi': api, '../../utils/appearance': { formatUptimeClock: () => '' },
    '../device/OtaCard.vue': { default: () => null },
  }) };
}
const active = { tfMounted: true, writeEnabled: true, intervalSec: 600 };
test('轮询发现写入故障或卸载后，刷新错误、开关与禁用状态；相同状态不重复读取', async () => {
  let status = active, reads = 0;
  const card = { mounted: true, writeEnabled: true, writeFaulted: false };
  const view = device(card, { loadHistoryStatus: async () => { reads++; return status; } });
  await flush();
  assert.match(view.text(), /长期保存已开启/);
  view.props.info.tfCard = { ...card };
  await flush();
  assert.equal(reads, 1);
  status = { ...active, writeEnabled: false, writeFaulted: true, lastWriteError: '写入中断' };
  view.props.info.tfCard.writeFaulted = true;
  await flush();
  assert.match(view.text(), /故障锁定只读.*自检并开启长期保存.*写入中断/);
  status = { ...active, tfMounted: false, writeEnabled: false };
  view.props.info.tfCard.mounted = false;
  await flush();
  assert.match(view.text(), /未挂载/);
  assert.equal(view.find('button').props.disabled, true);
});

test('保存中轮询发生变化，旧保存结果不能盖过新状态', async () => {
  const save = Promise.withResolvers();
  let status = active;
  const view = device({ mounted: true, writeEnabled: true }, {
    loadHistoryStatus: async () => status, updateHistoryConfig: () => save.promise,
  });
  await flush();
  view.find('select').props.onChange({ target: { value: '300' } });
  status = { ...active, writeEnabled: false, intervalSec: 300 };
  view.props.info.tfCard.writeEnabled = false;
  await flush();
  save.resolve({ ...active, intervalSec: 300 });
  await flush();
  assert.match(view.text(), /自检并开启长期保存/);
  assert.equal(view.find('select').props.value, 300);
});

test('初始无信息时不读真机；模拟自检未返回就切换来源时不得提交配置', async () => {
  const calls = [], probe = Promise.withResolvers();
  const view = device(null, {
    loadHistoryStatus: async mock => { calls.push(mock); return { ...active, writeEnabled: !mock }; },
    runHistoryProbe: mock => { calls.push(mock); return probe.promise; },
    updateHistoryConfig: (_, mock) => { calls.push('写入' + mock); return active; },
  });
  view.props.isMock = true;
  view.props.info = { ...view.info, tfCard: { mounted: true } };
  await flush();
  assert.deepEqual(calls, [true]);
  view.find('button').props.onClick();
  view.props.isMock = false;
  await flush();
  probe.resolve({ ...active, probeOk: true });
  await flush();
  assert.deepEqual(calls, [true, true, false]);
  assert.match(view.text(), /长期保存已开启/);
});

test('同来源轮询先报告自检通过时，仍按用户请求开启一次长期保存', async () => {
  const probe = Promise.withResolvers(), writes = [];
  let status = { ...active, writeEnabled: false };
  const view = device({ mounted: true, lastProbeOk: false }, {
    loadHistoryStatus: async () => status, runHistoryProbe: () => probe.promise,
    updateHistoryConfig: async (patch, mock) => { writes.push([patch, mock]); return status = active; },
  });
  await flush();
  view.find('button').props.onClick();
  view.props.info.tfCard.lastProbeOk = true;
  await flush();
  probe.resolve({ ...status, probeOk: true });
  await flush();
  assert.deepEqual(writes, [[{ writeEnabled: true }, false]]);
  assert.match(view.text(), /长期保存已开启/);
});

test('间隔保存响应丢失后仅读回实际值，核实失败则等系统轮询恢复', async () => {
  let reads = 0, writes = 0;
  const view = device({ mounted: true }, {
    loadHistoryStatus: async () => {
      if (++reads === 2) throw TypeError('Failed to fetch');
      return reads === 1 ? active : { ...active, intervalSec: 300 };
    },
    updateHistoryConfig: async () => { writes++; throw TypeError('设备连接中断'); },
  });
  await flush();
  view.find('select').props.onChange({ target: { value: '300' } });
  await flush();
  assert.equal(reads, 2);
  assert.match(view.text(), /状态未更新/);
  assert.doesNotMatch(view.text(), /TypeError|Failed to fetch/);
  assert.ok(!view.find('select') || view.find('select').props.disabled);
  for (let i = 0; i < 2; i++) {
    view.props.info = { ...view.info };
    await flush();
  }
  assert.equal(view.find('select').props.value, 300);
  assert.doesNotMatch(view.text(), /状态未更新|未生效/);
  assert.deepEqual([reads, writes], [3, 1]);
});

test('自检响应丢失不继续写配置，核实未开启时保留写卡错误', async () => {
  const calls = [];
  const view = device({ mounted: true }, {
    loadHistoryStatus: async () => {
      calls.push('读');
      return { ...active, writeEnabled: false, writeFaulted: calls.length > 1, lastWriteError: calls.length > 1 ? '卡已满' : '' };
    },
    runHistoryProbe: async () => { calls.push('自检'); throw TypeError('Failed to fetch'); },
    updateHistoryConfig: async () => { calls.push('开启'); return active; },
  });
  await flush();
  view.find('button').props.onClick();
  await flush();
  assert.deepEqual(calls, ['读', '自检', '读']);
  assert.match(view.text(), /故障锁定只读.*卡已满/);
  assert.doesNotMatch(view.text(), /TypeError|Failed to fetch/);
});

test('离线时不采信迟到的读取，恢复后仅核实一次，明确拒绝不重发', async () => {
  const first = Promise.withResolvers();
  let reads = 0;
  const view = device({ mounted: true }, {
    loadHistoryStatus: () => ++reads === 1 ? first.promise : active,
    updateHistoryConfig: async () => { throw Error('禁止写入'); },
  });
  view.props.offline = true;
  await flush();
  first.resolve(active);
  await flush();
  assert.match(view.text(), /状态未更新/);
  assert.doesNotMatch(view.text(), /长期保存已开启|刷新/);
  assert.equal(reads, 1);
  view.props.offline = false;
  view.props.info = { ...view.info };
  await flush();
  view.find('button').props.onClick();
  await flush();
  view.props.info = { ...view.info };
  await flush();
  assert.match(view.text(), /禁止写入/);
  assert.equal(reads, 2);
});

test('停止请求丢失且设备仍开启时提示未生效，不重复提交', async () => {
  let writes = 0;
  const view = device({ mounted: true }, {
    loadHistoryStatus: async () => active,
    updateHistoryConfig: async () => { writes++; throw TypeError('设备连接中断'); },
  });
  await flush();
  view.find('button').props.onClick();
  await flush();
  assert.match(view.text(), /长期保存已开启.*未生效/);
  assert.equal(writes, 1);
});

test('离线时仍保留已知写卡故障，切换来源则清除', async () => {
  const view = device({ mounted: true }, {
    loadHistoryStatus: async () => ({ ...active, writeFaulted: true, lastWriteError: '写入中断' }),
  });
  await flush();
  view.props.offline = true;
  await flush();
  assert.match(view.text(), /状态未更新.*写入中断/);
  view.props.isMock = true;
  await flush();
  assert.doesNotMatch(view.text(), /写入中断/);
});

test('卸载后丢失的保存响应不再触发核实', async () => {
  const save = Promise.withResolvers();
  let reads = 0;
  const view = device({ mounted: true }, {
    loadHistoryStatus: async () => { reads++; return active; }, updateHistoryConfig: () => save.promise,
  });
  await flush();
  view.find('button').props.onClick();
  view.app.unmount();
  save.reject(TypeError('设备连接中断'));
  await flush();
  assert.equal(reads, 1);
});

test('触摸滑动后松手恢复统计；鼠标松开仍悬停，移出才恢复', async () => {
  const rows = [20, 24].map((indoorC, i) => ({ indoorC, time: Date.UTC(2025,11,31,16,i) }));
  const view = mount('history/TrendChart', { rows, keys: ['indoorC'], title: '温度', unit: '℃', step: 0, interval: 60000 },
    { '../../utils/trend': compile('utils/trend.ts') });
  const svg = view.find('svg');
  svg.getBoundingClientRect = () => ({ left: 0, width: 100 });
  async function point(event, pointerType, clientX = 0) {
    svg.props['onPointer' + event]?.({ pointerType, clientX, currentTarget: svg });
    await nextTick();
  }
  const stats = /最高 24.0.*最低 20.0.*平均 22.0/;
  assert.match(view.text(), stats);
  await point('down', 'touch');
  assert.match(view.text(), /20.0 ℃/);
  await point('move', 'touch', 100);
  assert.match(view.text(), /24.0 ℃/);
  await point('up', 'touch');
  assert.match(view.text(), stats);
  await point('move', 'mouse');
  await point('up', 'mouse');
  assert.match(view.text(), /20.0 ℃/);
  await point('leave', 'mouse');
  assert.match(view.text(), stats);
  await point('down', 'touch');
  await point('cancel', 'touch');
  assert.match(view.text(), stats);
});

test('同秒和缺测不合并，断电空档断线，分桶不改变原始极值和加权均值', () => {
  const algo = compile('utils/trend.ts');
  const rows = [0,10,null,50].map((indoorHum,i)=>({indoorHum,time:Date.UTC(2024,0,1,i===3?2:0)}));
  const s = algo.trend(rows,'indoorHum',3600000);
  assert.deepEqual([s.min,s.max,s.avg],[0,50,20]);
  assert.deepEqual(s.points.map(p=>p[1]),[5,50]);
  assert.equal(algo.trend(rows,'outdoorC',0).points.length,0);
  assert.deepEqual(algo.trend(rows,'indoorHum',0).points.map(p=>p[1]),[0,10,null,50]);
  const chart = samples => mount('history/TrendChart',{rows:samples,keys:['indoorHum'],title:'湿度',unit:'%',step:0,interval:60000},
    {'../../utils/trend':algo}).find('path').props.d;
  assert.doesNotMatch(chart(rows.slice(0,2)),/NaN|Infinity/);
  assert.equal(chart([rows[0],rows[3]]).match(/M/g).length,2);
  assert.equal(chart([rows[0],rows[2],rows[1]]).match(/M/g).length,2);
});

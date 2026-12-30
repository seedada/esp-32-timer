/** 离线运行历史页；无参数，在仓库根目录执行 node tests/history_view.cjs。 */
const assert = require('node:assert/strict');
const { test } = require('node:test');
const { resolveObjectURL } = require('node:buffer');
const { mount: mountComponent, text, nodes, flush: settled } = require('./vue_fixture.cjs');
const sample = { time: Date.UTC(2026,1,1,1,30,45), key:'tf.20260201.0', indoorC: 23.4, outdoorC: null, indoorHum: 55.1, outdoorHum: null, pressureKpa: 101 };
const status = { tfMounted:true, writeEnabled:true, writeFaulted:false, intervalSec:600, lastWriteError:'' };
const snapshot = {rows:[sample],status,version:'20260201.20260201.1.2.3.1'};
const button = (root,label) => nodes(root).find(el => el.tag==='button' && text(el)===label).props;

/** t 用于卸载组件，range 可暂停首包之后的返回，例如 mount(t,()=>pending.promise)。 */
async function mount(t, range = async () => snapshot) {
  const timers = new Map();
  let id = 0, now = Date.parse('2026-02-01T15:59:58Z');
  const clock = {
    setTimeout(fn, delay) { timers.set(++id, { fn, delay }); return id; },
    clearTimeout(key) { timers.delete(key); },
  };
  class Today extends Date { static now() { return now; } }
  const api = { historyRange: range };
  let csv;
  const document = { createElement(tag) {
    assert.equal(tag, 'a');
    return { click() {
      assert.match(this.download, /\.csv$/);
      csv = resolveObjectURL(this.href);
      URL.revokeObjectURL(this.href);
    } };
  } };
  const { app, root } = mountComponent('views/HistoryView', { isMock: false, sensor: {} }, {
    '../../services/historyApi': api,
    '../history/TrendChart.vue': { default: () => '趋势图' },
  }, { window: clock, document, ...clock, Date: Today });
  t.after(() => app.unmount());
  await settled();
  return {
    api, root, csv: () => csv,
    // 请求未完成时还没有刷新定时器，单独推进时钟，例如 advance(3000) 跨过午夜。
    advance(ms) { now += ms; },
    async refresh(midnight=false) {
      assert.equal(timers.size, 1, '应安排一次定时刷新或重试');
      const [key, { fn, delay }] = timers.entries().next().value;
      assert.ok(delay > 0 && Number.isFinite(delay));
      if (midnight) { assert.equal(delay,2000); now += delay; }
      timers.delete(key);
      fn();
      await settled();
    },
  };
}

test('昨天的请求跨过午夜，立即按新的北京时间日期重查', async t => {
  const wait = Promise.withResolvers(), calls = [];
  const { root, advance } = await mount(t, async (...args) => {
    calls.push(args);
    return calls.length === 2 ? wait.promise : snapshot;
  });
  button(root,'昨天').onClick();
  await settled();
  assert.equal(calls[1][0], '2026-01-31');
  advance(3000);
  wait.resolve(snapshot);
  await settled();
  assert.equal(calls.length, 3);
  assert.deepEqual(calls[2].slice(0,2), ['2026-02-01','2026-02-01']);
  assert.equal(calls[2][4], undefined);
});

for (const manual of [false,true]) test(`${manual?'手动':'自动'}重试成功前不能导出旧快照`, async t => {
  const { root, api, refresh, csv } = await mount(t);
  api.historyRange = async () => { throw Error('读取超时'); };
  await refresh();
  const wait = Promise.withResolvers();
  api.historyRange = () => wait.promise;
  if (manual) button(root,'重试').onClick();
  else await refresh();
  await settled();
  assert.match(text(root), /上次完整/);
  assert.ok(button(root,'导出 CSV').disabled);
  button(root,'导出 CSV').onClick();
  assert.equal(csv(), undefined);
  wait.resolve({...snapshot,rows:[{...sample,indoorC:26.8}]});
  await settled();
  assert.doesNotMatch(text(root), /上次完整/);
  assert.ok(!button(root,'导出 CSV').disabled);
  button(root,'导出 CSV').onClick();
  assert.match(await csv().text(), /,26\.8,/);
});

function expectReading(root, reading) {
  assert.ok(nodes(root).some(el => el.tag === 'td' && text(el) === reading), `明细缺少 ${reading}：${text(root)}`);
}

test('写入错误尚未清除时不显示绿色长期保存，并说明原因', async t => {
  const { root } = await mount(t,async()=>({...snapshot,status:{...status,lastWriteError:'TF 卡空间不足'}}));
  assert.ok(!nodes(root).some(el => /\bok\b/.test(el.props.class) && text(el).includes('长期保存')));
  assert.match(text(root), /TF 卡空间不足/);
});

test('刷新失败保留旧快照，自动重试仍携带成功版本', async t => {
  const { root, api, refresh } = await mount(t);
  expectReading(root, '23.4');
  api.historyRange = async () => { throw Error('读取超时'); };
  await refresh();
  expectReading(root, '23.4');
  assert.match(text(root),/上次完整/);
  assert.ok(button(root,'导出 CSV').disabled);
  api.historyRange = async (...args) => {
    assert.equal(args[4],snapshot);
    return {...snapshot,rows:[{...sample,indoorC:26.8}]};
  };
  await refresh();
  expectReading(root, '26.8');
});

test('首包只有最近 20 条，不统计也不能导出；完成后导出全部同秒原始记录', async t => {
  const wait = Promise.withResolvers();
  const rows = Array.from({length:25},(_,i)=>({...sample,key:`tf.20260201.${i}`,indoorC:i}));
  const { root, csv } = await mount(t,async (...args)=>{
    args[5](rows.slice(-20),status);
    return wait.promise;
  });
  assert.match(text(root),/加载/);
  assert.doesNotMatch(text(root),/趋势图/);
  expectReading(root,'02-01 09:30:45');
  expectReading(root,'55.1');
  expectReading(root,'101.00');
  assert.equal(nodes(root).filter(el=>el.tag==='tr').length,21);
  assert.ok(button(root,'导出 CSV').disabled);
  wait.resolve({...snapshot,rows});
  await settled();
  assert.match(text(root),/趋势图/);
  const download = button(root,'导出 CSV');
  assert.ok(!download.disabled);
  download.onClick();
  const lines = (await csv().text()).split('\r\n');
  assert.equal(lines.length,26);
  assert.equal(lines[1],'2026-02-01 09:30:45,0.0,,55.1,,101.00');
  assert.equal(lines.at(-1),'2026-02-01 09:30:45,24.0,,55.1,,101.00');
});

test('续包校验失败保留首批明细，禁用导出且不绘图', async t => {
  const {root,csv} = await mount(t,async (...args)=>{
    args[5]([sample],status);
    throw Error('校验失败');
  });
  expectReading(root,'23.4');
  assert.match(text(root),/不完整/);
  assert.doesNotMatch(text(root),/趋势图/);
  assert.ok(button(root,'导出 CSV').disabled);
  button(root,'导出 CSV').onClick();
  assert.equal(csv(),undefined);
});

test('切换预设取消旧查询，迟到的首批和完整结果都不能覆盖昨天；北京时间午夜更新昨天',async t=>{
  const pending = Promise.withResolvers(), calls = [];
  const {root,refresh} = await mount(t,async (...args)=>{
    calls.push(args);
    return calls.length===1 ? pending.promise : snapshot;
  });
  button(root,'昨天').onClick();
  await settled();
  assert.ok(calls[0][3].aborted);
  const late = [{...sample,indoorC:99}];
  calls[0][5](late,status);
  pending.resolve({...snapshot,rows:late});
  await settled();
  expectReading(root,'23.4');
  assert.equal(calls[1][0],'2026-01-31');
  await refresh(true);
  assert.equal(calls[2][0],'2026-02-01');
  assert.equal(calls[2][4],undefined);
});

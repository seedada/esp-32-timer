/** 离线运行历史页；无参数，在仓库根目录执行 node tests/history_view.cjs。 */
const assert = require('node:assert/strict');
const { test } = require('node:test');
const { resolveObjectURL } = require('node:buffer');
const { mount: mountComponent, text, nodes, flush: settled } = require('./vue_fixture.cjs');
const time = '2026-02-01 09:30:00';
const sample = { time, indoorC: 23.4, outdoorC: null, indoorHum: 55, outdoorHum: null, pressureKpa: 101 };

/** t 用于卸载组件；例如 mount(t, {failed:['t.csv']}) 模拟单个来源失败。 */
async function mount(t, range = {}, lastWriteError = '') {
  const timers = new Map();
  let id = 0;
  const clock = {
    setTimeout(fn, delay) { timers.set(++id, { fn, delay }); return id; },
    clearTimeout(key) { timers.delete(key); },
  };
  // 固定北京时间，定时刷新不能因测试恰逢午夜而意外切换查询范围。
  class Today extends Date { static now() { return Date.parse('2026-02-01T02:00:00Z'); } }
  const api = {
    historyCache: () => new Map(),
    loadHistoryStatus: async () => ({ tfMounted: true, writeEnabled: true, writeFaulted: false,
      intervalSec: 600, lastWriteError }),
    historyRange: async () => ({ rows: [sample], failed: [], unknown: [], ...range }),
  };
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
    '../history/TrendChart.vue': { default: () => null },
  }, { window: clock, document, ...clock, Date: Today });
  t.after(() => app.unmount());
  await settled();
  return {
    api, root, csv: () => csv,
    async refresh() {
      assert.equal(timers.size, 1, '应安排一次定时刷新或重试');
      const [key, { fn, delay }] = timers.entries().next().value;
      assert.ok(delay > 0 && Number.isFinite(delay));
      timers.delete(key);
      fn();
      await settled();
    },
  };
}

function expectReading(root, reading) {
  assert.ok(nodes(root).some(el => el.tag === 'td' && text(el) === reading), `明细缺少 ${reading}：${text(root)}`);
}

test('写入错误尚未清除时不显示绿色长期保存，并说明原因', async t => {
  const { root } = await mount(t, {}, 'TF 卡空间不足');
  assert.ok(!nodes(root).some(el => /\bok\b/.test(el.props.class) && text(el).includes('长期保存')));
  assert.match(text(root), /TF 卡空间不足/);
});

test('状态刷新失败保留旧记录，自动重试成功后显示新值', async t => {
  const { root, api, refresh } = await mount(t);
  expectReading(root, '23.4');
  const healthy = api.loadHistoryStatus;
  api.loadHistoryStatus = async () => { throw Error('状态读取超时'); };
  api.historyRange = async () => ({ rows: [{ ...sample, indoorC: 26.8 }], failed: [], unknown: [] });
  await refresh();
  expectReading(root, '23.4');
  api.loadHistoryStatus = healthy;
  await refresh();
  expectReading(root, '26.8');
});

test('部分来源失败时提示不完整，仍能查看并导出有效记录', async t => {
  const { root, csv } = await mount(t, { failed: ['t.csv'] });
  expectReading(root, '23.4');
  assert.match(text(root), /不完整|部分.*(?:失败|缺失|未能|无法)/);
  const button = nodes(root).find(el => el.tag === 'button' && /导出.*CSV/.test(text(el)));
  assert.ok(button && !button.props.disabled, '导出 CSV 应可用');
  await button.props.onClick();
  assert.ok(csv(), '应触发 CSV 下载');
  assert.ok((await csv().text()).includes(`${time},23.4,,55,,101`));
});

test('无法解析的文件即使没有记录也提供原文件下载链接', async t => {
  const { root } = await mount(t, { rows: [], unknown: ['2025v.csv'] });
  assert.match(text(root), /未解析|未能解析|无法解析|未识别|无法识别/);
  assert.ok(nodes(root).some(el => el.tag === 'a' && el.props.href === '/api/history/download?path=2025v.csv'));
});

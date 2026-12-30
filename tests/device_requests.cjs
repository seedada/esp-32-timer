const { test } = require('node:test');
const assert = require('node:assert/strict');
const { compile } = require('./vue_fixture.cjs');

/** fetch 只接收脚本内的模拟应答，例如 node --test tests/device_requests.cjs，不读取设备。 */
function services(fetch) {
  const deps = { './deviceApi': { isPreviewQueryEnabled: () => false } };
  deps['../utils/historyCodec'] = compile('utils/historyCodec.ts');
  deps['./deviceRequest.ts'] = compile('services/deviceRequest.ts', {}, { fetch });
  return { ...compile('services/historyApi.ts', deps, { fetch }), ...compile('services/alarmApi.ts', deps, { fetch }) };
}

test('卡住的请求超时释放队列，已取消的历史查询不能再发出', async () => {
  const paths = [];
  const {deviceRequest} = compile('services/deviceRequest.ts', {}, {
    setTimeout: fn => { queueMicrotask(fn); },
    fetch: (path, {signal}) => {
      paths.push(path);
      if (path.endsWith('status')) return Promise.resolve(Response.json({}));
      return new Promise((_, reject) => signal.addEventListener('abort', () => reject(signal.reason)));
    },
  });
  const stopped = new AbortController();
  const slow = deviceRequest('/api/system/info');
  const canceled = deviceRequest('/api/history/range?begin=20240101&end=20240101', {signal: stopped.signal});
  stopped.abort();
  const recovered = deviceRequest('/api/history/status');
  await Promise.all([assert.rejects(slow, /暂未响应/), assert.rejects(canceled, {name:'AbortError'}), recovered]);
  assert.deepEqual(paths, ['/api/system/info','/api/history/status']);
});

test('跨页面请求等到前一份响应体读完才发出', async () => {
  const paths = [];
  let release;
  const api = services(async url => {
    paths.push(url);
    if (paths.length > 1) return Response.json({});
    return new Response(new ReadableStream({ start(c) { release = () => { c.enqueue(new TextEncoder().encode('{}')); c.close(); }; } }));
  });
  const pending = Promise.all([api.loadHistoryStatus(), api.loadAlarmConfig(false)]);
  await new Promise(setImmediate);
  const before = paths.slice();
  release(); await pending;
  assert.deepEqual(before, ['/api/history/status']);
  assert.deepEqual(paths, ['/api/history/status', '/api/alarm/config']);
});

test('断线后读取重试，写回执丢失不重放，后续读取可恢复', async () => {
  let calls = 0;
  const api = services(async () => {
    if ([1,3].includes(++calls)) throw new TypeError('Failed to fetch');
    return Response.json({intervalSec:600});
  });
  assert.equal((await api.loadHistoryStatus()).intervalSec,600);
  await assert.rejects(api.updateHistoryConfig({intervalSec:600}), /未确认|未收到/);
  assert.equal(calls,3);
  assert.equal((await api.loadHistoryStatus()).intervalSec,600);
});

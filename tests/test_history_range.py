"""离线验证历史区间查询，避免误连开发代理或设备。

参数：无；从项目根目录执行 python -I -B -X utf8 tests/test_history_range.py。
"""
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def test_history_range() -> None:
    """只替换预览开关和网络，保留实际 CSV 解析、分段解码和合并流程。"""
    script = r"""
const assert = require('node:assert/strict');
const ts = require('./node_modules/typescript');
function load(file) {
  const src = require('node:fs').readFileSync(`src/${file}.ts`, 'utf8');
  const code = ts.transpileModule(src, { compilerOptions: {
    module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022,
  }}).outputText;
  const exports = {};
  new Function('exports', 'require', code)(exports, name => {
    if (name === './deviceRequest.ts') return load('services/deviceRequest');
    if (name === './deviceApi') return { isPreviewQueryEnabled: () => false };
    if (name === '../utils/csvParser') return parser;
    throw Error(name);
  });
  return exports;
}
const parser = load('utils/csvParser');
const { historyRange } = load('services/historyApi');
const time = '2026-02-01 23:59:59';
const first = '2026-01-30 00:00:00';
const files = {
  't.csv': `${time},柳州,,23,65,101.2`,
  'w.csv': `${time},柳州,9,81,22,65,101.2`,
  '2025v.csv': '2026-01-31 01:00:00,20,1012',
  'clock_v2/log_202601.csv': `time,indoor_c,outdoor_c,outdoor_hum,pressure_kpa,weather\n${first},20,,,101,晴`,
  'clock_v2/log_202602.csv': `time,indoor_c,outdoor_c,outdoor_hum,pressure_kpa,weather\n${time},25,12,,,晴`,
  'clock_v2/day_20260201.csv': `时间,室内湿度,室内温度,室外湿度,气压(hPa)\r\n${time},55,26,,1008.5\r\n2026-02-02 00:00:00,50,20,,`,
};
async function run() {
  const row = path => parser.parseHistoryCsv(files[path], path).rows[0];
  assert.equal(row('t.csv').indoorHum, 65);
  assert.equal(row('w.csv').indoorHum, 65);
  assert.equal(row('clock_v2/log_202601.csv').indoorHum, null);
  assert.equal(row('clock_v2/day_20260201.csv').indoorHum, 55);
  assert.equal(parser.parseHistoryCsv(`time,indoor_c,indoor_hum,pressure_kpa\n${first},20,45,101`).rows[0].indoorHum, 45);
  const controller = new AbortController();
  Date.now = () => Date.parse('2026-02-01T02:00:00Z');
  const cache = new Map();
  const query = (mock = false, mounted = true) => historyRange('2026-01-30', '2026-02-01', mock, mounted, controller.signal, cache);
  const offsets = [];
  const paths = [];
  let active = false;
  global.fetch = async (url, {signal}) => {
    assert.ok(signal instanceof AbortSignal && !signal.aborted);
    assert(!active, '设备请求必须串行');
    active = true;
    await Promise.resolve();
    active = false;
    if (url === '/api/history/ram') return Response.json([
      {time, indoorC: 0, outdoorC: null}, {time: '2026-01-29 23:59:59', indoorC: 18},
    ]);
    const {pathname, searchParams} = new URL(url, 'http://localhost');
    assert.equal(pathname, '/api/history/chunk');
    const path = searchParams.get('path');
    const offset = Number(searchParams.get('offset'));
    if (path.endsWith('day_20260201.csv')) offsets.push(offset);
    if (!offset) paths.push(path);
    if (!files[path]) return new Response(null, {status: 404});
    // 故意把中文字符、换行和末尾无换行的记录分到不同响应中。
    const bytes = Buffer.from(files[path]);
    const end = Math.min(offset + 7, bytes.length);
    return new Response(bytes.subarray(offset, end), {headers: {'X-Next-Offset': end === bytes.length ? 0 : end}});
  };
  const {rows:ram} = await query(false, false);
  assert.equal(ram.length, 1);
  assert.equal(ram[0].indoorHum, null);
  assert.deepEqual(paths, []);
  const {rows, unknown} = await query();
  assert.deepEqual(unknown, ['2025v.csv']);
  assert.deepEqual(rows.map(r => r.time), [first, time]);
  assert.deepEqual(rows[1], {time, indoorC: 0, indoorHum: 55, outdoorC: 12, outdoorHum: 81, pressureKpa: 100.85});
  assert.equal(paths.length, new Set(paths).size);
  assert(paths.includes('clock_v2/day_20260131.csv'));
  // 跨过旧 HTTP 缓存期后，只能读当天的新增字节，不能重新下载旧日志。
  paths.length = offsets.length = 0;
  const today = 'clock_v2/day_20260201.csv';
  const bytes = Buffer.byteLength(files[today]);
  files[today] += '\r\n2026-02-01 10:00:00,48,21,,\r\n';
  Date.now = () => Date.parse('2026-02-01T02:10:00Z');
  const next = await query();
  assert.equal(next.rows[1].indoorHum, 48);
  assert.equal(offsets[0], bytes);
  assert.deepEqual(paths, []);
  assert.deepEqual(next.unknown, ['2025v.csv']);
  await query(false, false);
  assert.equal(cache.size, 0);
  files['2025v.csv'] = `时间,室内湿度\n2026-01-31 01:00:00,42`;
  assert.equal((await query()).rows[1].indoorHum, 42);
  const fetchOk = global.fetch;
  cache.clear();
  global.fetch = (url, options) => url.includes('w.csv') ? new Response(null,{status:503}) : fetchOk(url,options);
  const partial = await query();
  assert.deepEqual(partial.failed, ['w.csv']);
  assert.equal(partial.rows.at(-1).indoorC, 0);
  assert.equal(partial.rows.at(-1).indoorHum, 55);
  global.fetch = fetchOk;
  assert.equal((await query()).rows.at(-1).outdoorHum, 81);
  global.fetch = async () => { throw Error('预览不应访问设备'); };
  Date.now = () => Date.parse('2026-02-01T02:00:00Z');
  const {rows:demo} = await query(true);
  assert.equal(cache.size, 0);
  assert.equal(demo.at(-1).time, '2026-02-01 10:00:00');
  assert.deepEqual([...new Set(demo.map(r => r.time.slice(0, 10)))], ['2026-01-30','2026-01-31','2026-02-01']);
  assert(demo.some(r => r.outdoorC === null && r.indoorHum !== null));
  global.fetch = async url => url.endsWith('/ram') ? Response.json([]) : new Response(null, {status: 503});
  await assert.rejects(query(), /503/);
  global.fetch = async url => url.endsWith('/ram') ? Response.json([]) : new Response('x', {headers: {'X-Next-Offset': '1'}});
  await assert.rejects(query());
  controller.abort();
  await assert.rejects(query(true), {name: 'AbortError'});
}
run().catch(error => {console.error(error); process.exitCode = 1;});
"""
    subprocess.run(['node', '-'], input=script, encoding='utf-8', cwd=ROOT / 'web', check=True, timeout=20)


if __name__ == '__main__':
    test_history_range()
    print('PASS: 历史区间查询与分段 CSV 解析')

const assert = require('node:assert/strict');
const { compile } = require('./vue_fixture.cjs');

// node tests/ota_upload.cjs：不同分片使用不同内容，避免偏移正确却重复发送首片。
const file = new File([Buffer.alloc(16384, 1), Buffer.alloc(16384, 2), 'end'], 'firmware.bin');
const md5 = 'abcdef0123456789abcdef0123456789';
const done = { ok: true, rebooting: true, targetPartition: 'app1' };
const ack = writtenBytes => ({ ok: true, session: 'a+b', writtenBytes });
const start = `start?size=32771&md5=${md5}`;
const resume = 'resume?session=a%2Bb';
const finish = 'finish?session=a%2Bb';
const chunk = offset => `chunk?session=a%2Bb&offset=${offset}`;

/** replies 按请求顺序模拟响应，例如 [ack(0), null, ack(16384)] 表示首片写入后丢失回执。 */
function device(replies, preview = false) {
  const paths = [], progress = [], bodies = [], delays = [];
  const timer = (fn, ms) => {
    if (ms === 12000 && replies[0] === 'timeout') queueMicrotask(fn);
    else if (ms !== 12000) {
      delays.push(ms);
      queueMicrotask(fn);
    }
  };
  const api = compile('services/otaApi.ts', { './deviceRequest.ts': {}, './deviceApi': { isPreviewQueryEnabled: () => preview } }, {
    __FIRMWARE_VERSION__: 'test', window: { setTimeout: timer }, setTimeout: timer,
    async fetch(url, init) {
      paths.push(url.slice('/api/ota/'.length));
      bodies.push({ url, init, busy: api.otaUploading });
      const reply = replies.shift();
      if (reply === null) throw new TypeError('offline');
      if (reply === 'timeout') {
        await Promise.resolve();
        init.signal.throwIfAborted();
        return Response.json(done);
      }
      if (typeof reply === 'number') return Response.json({ ok: false, error: `错误${reply}` }, { status: reply });
      return Response.json(reply ?? {});
    },
  });
  const upload = mock => api.uploadOtaFirmware(file, md5, (bytes, retry) => progress.push([bytes, retry]), mock);
  return { api, paths, progress, bodies, delays, upload };
}

async function main() {
  // 先断在写入前，再断在写入后。仅第一片需要重发，末片必须恰好 3 字节。
  const d = device([ack(0), null, ack(0), ack(16384), null, ack(32768), ack(32771), done]);
  const active = d.upload();
  assert.equal(d.api.otaUploading, true);
  await assert.rejects(d.upload(), /正在上传/);
  assert.deepEqual(await active, done);
  assert.equal(d.api.otaUploading, false);
  assert.deepEqual(d.paths, [start, chunk(0), resume, chunk(0), chunk(16384), resume, chunk(32768), finish]);
  assert.deepEqual(d.progress, [[0, 0], [0, 1], [16384, 0], [16384, 1], [32768, 0], [32771, 0]]);
  for (const { url, init, busy } of d.bodies) {
    assert.ok(busy && url.startsWith('/api/ota/'));
    assert.equal(init.method, 'POST');
    assert.ok(init.signal instanceof AbortSignal);
    if (url.includes('/chunk?')) {
      const offset = Number(url.split('offset=')[1]);
      assert.deepEqual([...init.body.keys()], ['firmware']);
      assert.deepEqual(await init.body.get('firmware').arrayBuffer(), await file.slice(offset, offset + 16384).arrayBuffer());
    } else assert.equal(init.body, undefined);
  }

  // 建立会话前设备可能仍在同步天气，此时不能误报已有断点。
  const busy = device(Array(6).fill(503));
  await assert.rejects(busy.upload(), /错误503/);
  assert.deepEqual(busy.paths, Array(6).fill(start));
  const recovered = device([503, ack(32768), 408, 503, ack(32768), ack(32771), done]);
  await recovered.upload();
  assert.deepEqual(recovered.paths, [start, start, chunk(32768), resume, resume, chunk(32768), finish]);
  const lost = device([ack(0), ...Array(5).fill([null, ack(0)]).flat(), null]);
  await assert.rejects(lost.upload(), /重选|重新选择/);
  assert.equal(lost.api.otaUploading, false);
  assert.equal(lost.paths.filter(p => p === chunk(0)).length, 6);
  assert.equal(lost.delays.length, 5);
  assert.ok(lost.delays[4] > lost.delays[0]);
  for (const status of [400, 409, 422, 500]) {
    const rejected = device([ack(0), status]);
    await assert.rejects(rejected.upload(), new RegExp(`错误${status}`));
    assert.deepEqual(rejected.paths, [start, chunk(0)]);
  }
  for (const replies of [[ack(1)], [ack(0), ack(32768)], [ack(0), null, ack(32768)], [ack(0), null, { ...ack(0), session: 'new' }]]) {
    await assert.rejects(device(replies).upload(), /偏移|会话/);
  }
  for (const reply of [null, 'timeout', 503, { ok: true }]) {
    const uncertain = device([ack(file.size), reply]);
    await assert.rejects(uncertain.upload(), /检查设备/);
    assert.deepEqual(uncertain.paths, [start, finish]);
  }
  for (const preview of [true, false]) {
    const mock = device([], preview);
    assert.deepEqual(await mock.upload(!preview), done);
    assert.deepEqual(mock.paths, []);
    assert.equal(mock.progress.at(-1)[0], file.size);
  }
  console.log('OTA 分片上传离线测试通过');
}
main().catch(error => { console.error(error); process.exitCode = 1; });

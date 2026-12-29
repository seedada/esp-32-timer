const assert = require('node:assert/strict');
const { compile } = require('./vue_fixture.cjs');
const image = require('node:fs').readFileSync('dist/firmware.bin');
const file = new File([image], 'firmware.bin');

/** node tests/ota_weak.cjs：rate 是每秒有效字节，0 表示先快后慢再恢复。
 * 用虚拟时间累计请求耗时，模拟断在写前、写后和连续离线，不访问设备。 */
async function simulate(rate) {
  let now = 0, deadline = 0, written = 0, attempts = 0, probes = 0, finish = 0, offlineUntil = 0;
  const sizes = new Set(), limits = new Set(), output = [];
  const api = compile('services/otaApi.ts', { './deviceRequest.ts': {}, './deviceApi': { isPreviewQueryEnabled: () => false } }, {
    __FIRMWARE_VERSION__: 'test', performance: { now: () => now },
    window: { setTimeout(fn, ms) { now += ms; queueMicrotask(fn); } },
    setTimeout(fn, ms) { if (ms < 12000) { now += ms; queueMicrotask(fn); } else deadline = ms; }, clearTimeout() {},
    async fetch(path, init) {
      const ack = () => Response.json({ ok: true, session: 'test', adaptive: true, writtenBytes: written });
      if (path.includes('/start?')) { assert.equal(attempts, 0); return ack(); }
      if (path.includes('/resume?')) {
        probes++;
        if (now < offlineUntil) throw Error('暂时离线');
        return ack();
      }
      if (path.includes('/finish?')) { finish++; return Response.json({ ok: true, rebooting: true, targetPartition: 'app1' }); }
      const part = init.body.get('firmware');
      assert.equal(Number(new URL(path, 'http://localhost').searchParams.get('offset')), written);
      assert.ok(part.size > 0 && part.size <= 16384);
      attempts++;
      if (written + part.size < file.size) sizes.add(part.size);
      limits.add(deadline);
      const speed = rate || (attempts >= 8 && attempts < 20 ? 256 : 65536);
      const duration = 300 + (part.size + 256) * 1000 / speed;
      const server = Math.min(24000, 12000 + Math.ceil((part.size + 256) / 1024) * 1000);
      now += Math.min(deadline, server, duration);
      if (attempts === 3) { offlineUntil = now + 40000; throw Error('写入前断线'); }
      if (duration >= Math.min(deadline, server)) throw Error('超时');
      output.push(Buffer.from(await part.arrayBuffer()));
      written += part.size;
      if (attempts === 6) throw Error('写入后丢回执');
      return ack();
    },
  });
  await api.uploadOtaFirmware(file, 'a'.repeat(32), () => {});
  assert.deepEqual(Buffer.concat(output), image);
  assert.ok(probes > 5 && finish === 1 && limits.size > 1);
  assert.ok(sizes.has(512));
  if (!rate) assert.ok(sizes.has(16384));
  console.log(rate || '变速', 'B/s，分片', [...sizes], '断点查询', probes, '完整字节', written);
}
(async () => { for (const rate of [512, 256, 128, 0]) await simulate(rate); })().catch(e => { console.error(e); process.exitCode = 1; });

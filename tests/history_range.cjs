/** 参数为 Python 生成的十六进制记录，例：python -X utf8 tests/test_history_range.py。 */
const assert = require('node:assert/strict');
const { compile } = require('./vue_fixture.cjs');
const golden = Buffer.from(process.argv[2], 'hex');
const status = { intervalSec: 60, writeEnabled: true, writeFaulted: false, lastWriteError: '', tfMounted: true };
const version = '20240101.20240101.1.2.3.1';
const meta = { version, mode: 'full', status, segments: [['tf',20240101,0,1]], next: null, error: '' };
const paths = [];
let reply, preview = false;
const { historyRange } = compile('services/historyApi.ts', {
  './deviceApi': { isPreviewQueryEnabled: () => preview },
  '../utils/historyCodec': compile('utils/historyCodec.ts'),
  './deviceRequest.ts': compile('services/deviceRequest.ts', {}, { fetch: async (url, {signal}) => {
    signal.throwIfAborted();
    paths.push(url);
    return reply(url);
  }}),
});
/** 元数据覆盖项 patch 与原始字节 data 可独立篡改，例如 packet({next:'0'})。 */
function packet(patch = {}, data = golden) {
  const json = Buffer.from(JSON.stringify({ ...meta, ...patch }));
  const size = Buffer.alloc(2);
  size.writeUInt16LE(json.length);
  return Buffer.concat([size, json, data]);
}
const date = '2024-01-01';
const signal = new AbortController().signal;
const query = (previous, first) => historyRange(date,date,false,signal,previous,first);
const path = '/api/history/range?begin=20240101&end=20240101';
const next = `${version}.19723.1`;
const tail = { next, segments: [['tf',20240101,1,1]] };
const empty = Buffer.alloc(0);
const conflict = () => new Response(null,{status:409});

async function run() {
  reply = () => new Response(packet());
  const result = await query();
  assert.deepEqual(paths, [path]);
  const [r] = result.rows;
  assert.deepEqual([r.time,r.indoorC,r.indoorHum,r.outdoorC,r.outdoorHum,r.pressureKpa], [1704067200000,-1.3,0,null,65,100.85]);
  reply = () => new Response(packet({ mode:'same',segments:[],status:{...status,intervalSec:300} },empty));
  const same = await query(result);
  assert.equal(same.rows,result.rows);
  assert.equal(same.status.intervalSec,300);
  assert.equal(paths.at(-1),path+'&version='+version);
  const delta = { mode:'delta',version:'20240101.20240101.1.2.4.1',segments:[['tf',20240101,1,1],['ram',20240101,4,1]] };
  reply = () => new Response(packet(delta,Buffer.concat([golden,golden])));
  const old = {...result, rows:[r,{...r,key:'ram.20240101.3'}]};
  const appended = await query(old);
  assert.deepEqual(appended.rows.map(r=>r.key),['tf.20240101.0','tf.20240101.1','ram.20240101.4']);
  assert.equal(old.rows[1].key,'ram.20240101.3');
  reply = () => new Response(packet({...delta,segments:[['tf',20240101,3,1]]}));
  await assert.rejects(query(result));
  assert.equal(result.rows.length,1);
  const corrupt = Buffer.from(golden);
  corrupt[5] ^= 1;
  for (const bad of [empty,packet({},corrupt),packet({},golden.subarray(1)),packet({segments:[]}),
    packet({segments:[['tf',20240102,0,1]]}),packet({segments:[['tf',20240101,-1,1]]}),
    packet({segments:[['tf',20240101,0,513]]},Buffer.alloc(8208)),packet({status:null}),
    packet({version:'20240101.20240102.1.2.3.1'}),packet({mode:'same'}),packet({error:'读取失败'}),
    packet({next:`${version}.19723.65537`}),packet({next:`${version}.19722.5`}),packet({next:`${version}.19723.0`}),
    packet({next:`${version}.1.19723.2`}),packet({next:`20240101.20240101.9.2.3.1.19723.1`})]) {
    reply = () => new Response(bad);
    await assert.rejects(query());
  }
  for (const patch of [{next},{next:`${version}.19723.2`},{version:'20240101.20240101.1.2.5.1'},{error:'读卡失败'}]) {
    reply = url => new Response(packet(url.includes('cursor') ? patch : tail));
    await assert.rejects(query());
  }
  reply = url => new Response(url.includes('cursor') ? packet() : packet({next,segments:[['tf',20240101,1,10]]},Buffer.concat(Array(10).fill(golden))));
  assert.deepEqual((await query()).rows.map(r=>r.key),Array.from({length:11},(_,i)=>`tf.20240101.${i}`));
  reply = url => url.includes('cursor') ? conflict() : new Response(packet(url.includes('version') ? tail : {}));
  assert.equal((await query(result)).rows.length,1);
  assert.deepEqual(paths.slice(-3),[path+'&version='+version,path+'&cursor='+next,path]);
  const before = paths.length;
  reply = conflict;
  await assert.rejects(query(), /409/);
  assert.equal(paths.length-before,2);
  reply = () => new Response(packet(tail));
  const cancelled = new AbortController();
  await assert.rejects(historyRange(date,date,false,cancelled.signal,undefined,()=>cancelled.abort()),{name:'AbortError'});
  assert.equal(paths.length-before,3);
  const requests = paths.length;
  for (const end of ['2024-02-01','2023-12-31','2024-01-32','']) await assert.rejects(historyRange(date,end,false,signal));
  for (preview of [true,false]) {
    const demo = await historyRange(date,'2024-01-03',!preview,signal,result);
    assert.equal(demo.rows.length,432);
    assert.equal(demo.rows[0].time,1704038400000);
    assert.equal(demo.version,'');
  }
  assert.equal(paths.length,requests);
  for (const days of [1,7,30,31]) {
    await defaultInterval(days);
    await measure(days);
  }
}

/** days 为一月内的连续天数，如 measure(31) 模拟每分钟一条。预生成响应，计时不含构造数据。 */
async function measure(days) {
  const end = `2024-01-${String(days).padStart(2,'0')}`;
  const id = `20240101.${end.replaceAll('-','')}.1.2.3.1`;
  const responses = [], daily = [];
  let bytes = 0;
  for (let day=days; day; day--) {
    const data = Buffer.alloc(1440*16);
    for (let i=0; i<1440; i++) {
      const offset = i*16;
      golden.copy(data,offset);
      data.writeUInt32LE(1704038400+(day-1)*86400+i*60,offset);
      let crc = 65535;
      for (const byte of data.subarray(offset,offset+14)) {
        for (let bit=7; bit>=0; bit--) {
          const feedback = (crc>>15) ^ ((byte>>bit)&1);
          crc = ((crc*2)&65535) ^ (feedback ? 4129 : 0);
        }
      }
      data.writeUInt16LE(crc,offset+14);
    }
    daily.push(data.subarray(0,16));
    for (let n=1440; n>0; n-=512) {
      const offset = Math.max(0,n-512);
      const next = offset ? `${id}.${19722+day}.${offset}` : day>1 ? `${id}.${19721+day}.65537` : null;
      const body = packet({version:id,next,status:responses.length ? undefined : status,
        segments:[['tf',20240100+day,offset,n-offset]]},data.subarray(offset*16,n*16));
      responses.push(body);
      bytes += body.length;
    }
  }
  if (days === 7) {
    const segments = daily.map((_,i)=>['tf',20240107-i,0,1]);
    const previous = {version:id,rows:[],status};
    reply = () => new Response(packet({version:id,segments},Buffer.concat(daily)));
    await assert.rejects(historyRange(date,end,false,signal));
    reply = () => new Response(packet({version:id.replace('.3.1','.10.1'),mode:'delta',segments},Buffer.concat(daily)));
    assert.equal((await historyRange(date,end,false,signal,previous)).rows.length,7);
    reply = () => new Response(packet({version:id,segments:segments.slice(0,4)},Buffer.concat(daily.slice(0,4))));
    assert.equal((await historyRange(date,end,false,signal)).rows.length,4);
  }
  let count = 0, first, recent;
  reply = () => new Response(responses[count++]);
  const start = performance.now();
  const {rows} = await historyRange(date,end,false,signal,undefined,rows => {
    first = performance.now()-start;
    recent = rows;
  });
  const elapsed = performance.now()-start;
  assert.equal(rows.length,days*1440);
  assert.equal(count,responses.length);
  assert.deepEqual(recent,rows.slice(-20));
  assert.equal(rows[0].time,1704038400000);
  assert.equal(rows.at(-1).time,1704038400000+(days*1440-1)*60000);
  console.log(`${days} 天 ${rows.length} 条，${count} 请求，响应体 ${bytes} B，首批 ${first.toFixed(2)} ms，完整 ${elapsed.toFixed(2)} ms`);
}
/** days 为连续天数。模拟软件 SPI 在不触发时间片限制时的逻辑读操作；不计 FAT 元数据扇区。
 * 例如 defaultInterval(30) 须逐条还原 4320 个时间戳，不以请求数代替数据校验。 */
async function defaultInterval(days) {
  const end = `2024-01-${String(days).padStart(2,'0')}`;
  const id = `20240101.${20240100+days}.1.0.0.3`;
  const files = Array.from({length:days},(_,i)=>{
    const bytes = Buffer.alloc(144*16);
    for(let n=0;n<144;n++) {
      const p=n*16;
      golden.copy(bytes,p);
      bytes.writeUInt32LE(1704038400+(i*144+n)*600,p);
      let crc=65535;
      for(const b of bytes.subarray(p,p+14)) {
        crc ^= b<<8;
        for(let bit=0;bit<8;bit++) crc=((crc<<1)^(crc&32768?4129:0))&65535;
      }
      bytes.writeUInt16LE(crc,p+14);
    }
    return bytes;
  });
  let day=days,left=144,opens=0,sectors=0,requests=0,bytes=0,first;
  reply = url => {
    requests++;
    const segments=[], chunks=[];
    let capacity=512;
    for(let i=0;i<4 && day && capacity;i++) {
      opens++;
      const top=left;
      while(left && capacity) {
        const size=Math.min((left-1)%32+1,capacity);
        sectors++; left-=size; capacity-=size;
      }
      chunks.push(files[day-1].subarray(left*16,top*16));
      segments.push(['tf',20240100+day,left,top-left]);
      if(!left) { day--; left=144; }
    }
    const next=day ? `${id}.${19722+day}.${left===144?65537:left}` : null;
    const body=packet({version:id,segments,next,status:url.includes('cursor')?undefined:status},Buffer.concat(chunks));
    bytes+=body.length;
    return new Response(body);
  };
  const start=performance.now();
  const cache=await historyRange(date,end,false,signal,undefined,()=>first=performance.now()-start);
  const elapsed=performance.now()-start;
  assert.equal(cache.rows.length,days*144);
  cache.rows.forEach((row,i)=>assert.equal(row.time,1704038400000+i*600000));
  assert.equal(requests,Math.ceil(days*144/512));
  console.log(`默认 ${days} 天 ${requests} 请求，${bytes} B，模拟打开 ${opens} 次、读 ${sectors} 数据扇区，首批 ${(first??elapsed).toFixed(2)} / 完整 ${elapsed.toFixed(2)} ms`);
  const before=paths.length;
  reply=()=>new Response(packet({version:id,mode:'same',segments:[]},empty));
  assert.equal((await historyRange(date,end,false,signal,cache)).rows,cache.rows);
  assert.equal(paths.length,before+1);
  if(days===30) {
    reply=()=>new Response(packet({version:id.replace('.0.0.3','.0.1.3'),mode:'delta',segments:[['tf',20240130,144,1]]},files[29].subarray(-16)));
    assert.equal((await historyRange(date,end,false,signal,cache)).rows.length,4321);
    assert.equal(paths.length,before+2);
  }
}
run().catch(e => { console.error(e); process.exitCode = 1; });

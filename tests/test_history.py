"""用 Xtensa 编译器实际展开采样编码，避免只比较两份同源算法。
参数：PLATFORMIO_CORE_DIR 可指定工具链。示例：python -X utf8 tests/test_history.py。
"""
import binascii
import os
import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FW = ROOT / 'firmware'


def test_history():
    """同一黄金样本也交给网页解码；半值、缺测和负数均不能靠截断实现。"""
    data = struct.pack('<I5h', 1704067200, -13, 0, -32768, 650, 10085)
    golden = data + struct.pack('<H', binascii.crc_hqx(data, 65535))
    core = Path(os.environ.get('PLATFORMIO_CORE_DIR', ROOT / '.pio-core'))
    compiler = core.resolve() / 'packages/toolchain-xtensa-esp32/bin/xtensa-esp32-elf-g++'
    code = '''#include "storage/history_logic.h"
using namespace storage;
constexpr HistoryRecord r = encodeRecord(1704067200, -1.25f, 0, NAN, 65, 100.85f);
static_assert(sizeof(r)==16 && kHistoryRamCapacity==144 && kHistoryMaxFileBytes==1048576, "limits");
static_assert(quantize(1.25f,10)==13 && quantize(50000,10)==-32768, "range");
static_assert(validRecord(r) && recordEpoch(r)==1704067200, "round trip");
static_assert(!hasReading(encodeRecord(1,NAN,NAN,NAN,NAN,NAN)), "empty");
// 第三条从第 32 字节开始；只有可靠的回读才能改变待确认标记。
constexpr auto pending = kUncertain | 2u;
constexpr auto other = encodeRecord(1704067260, 20, 50, NAN, NAN, NAN);
static_assert(recoveredSlot(pending, r, true, 32, nullptr)==kRamOnly, "absent");
static_assert(recoveredSlot(pending, r, true, 39, nullptr)==kRamOnly, "short write");
static_assert(recoveredSlot(pending, r, true, 48, &other)==kRamOnly, "reused slot");
static_assert(recoveredSlot(pending, r, true, 48, &r)==2, "saved once");
static_assert(recoveredSlot(pending, r, false, 0, nullptr)==pending, "open failed");
static_assert(recoveredSlot(pending, r, true, 48, nullptr)==pending, "read failed");
static_assert(recoveredSlot(pending, r, false, 48, &r)==pending, "close failed");
constexpr bool snapshots() {
  HistoryRing ring{};
  for (int i=0; i<144; ++i) ring.push(r).slot=i;
  const auto a=ring.sequence(), day=historyDay(recordEpoch(r));
  ring.push(encodeRecord(1704153600,1,2,3,4,5)).slot=0;
  ring.push(r);
  ring.push(r).slot=144;
  const auto b=ring.sequence();
  ring.push(r).slot=145;
  return ring.size()==144 && ring.at(0).seq==5 && snapshotLimit(ring,a,day,146)==144 &&
    snapshotLimit(ring,b,day,146)==145 && snapshotLimit(ring,a,day+1,1)==0 &&
    snapshotLimit(ring,a,day,146)==144;
}
static_assert(snapshots(), "rollback and concurrent readers");
constexpr int packets(int days,int samples) {
  int requests=0, remaining=samples, total=0;
  while(days) {
    ++requests;
    int capacity=512;
    for(int visits=0; visits<4 && capacity && days; ++visits) {
      while(remaining && capacity) {
        int count=sectorRecords(remaining,capacity);
        if(count<=0 || count>32 || count>capacity || count>remaining) return -1;
        remaining-=count; capacity-=count; total+=count;
      }
      if(!remaining) { --days; remaining=samples; }
    }
  }
  return total*1000+requests;
}
static_assert(packets(1,144)==144001 && packets(30,144)==4320009 && packets(31,1440)==44640088,"bounded reads");
'''
    code += '\n'.join(f'static_assert(r.bytes[{i}]=={v}, "byte {i}");' for i, v in enumerate(golden))
    subprocess.run([str(compiler), '-std=c++14', '-Iinclude', '-x', 'c++', '-fsyntax-only', '-'],
                   cwd=FW, input=code, text=True, check=True)
    driver = (FW / 'src/hardware/tf_card_driver.cpp').read_text('utf-8')
    service = (FW / 'src/storage/history_service.cpp').read_text('utf-8')
    web = (FW / 'src/web_server.cpp').read_text('utf-8')
    assert 'RES_WRPRT' in driver and 'f_mkfs' not in driver
    for gate in ('ScopedWriteUnlock', 'state_.writeEnabled && state_.probeOk', 'isWriteFaulted()', '32768', 'f_sync', 'f_close', 'f_truncate'):
        assert gate in service, gate
    for route in ('ram', 'files', 'chunk', 'read', 'download'):
        assert '/api/history/' + route not in web
    assert '/api/history/range' in web and web.count('ota_.isBusy()') >= 2


if __name__ == '__main__':
    test_history()

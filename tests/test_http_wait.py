"""用模拟时钟检查连接等待和断流边界。用法：python -X utf8 tests/test_http_wait.py。"""
import os
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
core = Path(os.environ.get('PLATFORMIO_CORE_DIR') or root / '.pio-core')
compiler = core / 'packages/toolchain-xtensa-esp32/bin' / ('xtensa-esp32-elf-g++' + ('.exe' if os.name == 'nt' else ''))
include = root / 'firmware/include'
assert (include / 'http_receive.h').exists(), '尚未限制分片接收等待'
subprocess.run([str(compiler), '-std=c++14', '-fsyntax-only', '-x', 'c++', '-I' + str(include), '-'], check=True, input=b'''
#include "http_receive.h"
using namespace clock_http;
struct Socket {
  unsigned ms, next;
  bool online;
  constexpr unsigned now() const { return ms; }
  constexpr void pause() { ms += 2; }
  constexpr bool connected() const { return online; }
  constexpr int read() {
    if (ms < next) return -1;
    next += 1000;
    return 0;
  }
};
constexpr bool receive() {
  Socket stalled{0,2000,true}, drip{0,0,true}, closed{0,1,false};
  Deadline idle(0), total(0), disconnected(0);
  if (readByte(stalled,idle,stalled)!=-1 || stalled.ms!=1500) return false;
  if (readByte(closed,disconnected,closed)!=-1 || closed.ms) return false;
  for(int i=0;i<10;i++) if(readByte(drip,total,drip)!=0) return false;
  return readByte(drip,total,drip)==-1 && drip.ms==10000;
}
static_assert(receive(), "socket stalls, NUL, disconnect, drip");
constexpr bool samples() {
  Deadline d(100);
  if (d.expired(1599) || !d.expired(1600)) return false;
  for (unsigned t=1100;t<=9100;t+=1000) {
    if (d.expired(t)) return false;
    d.progress(t);
  }
  if (d.expired(10099) || !d.expired(10100)) return false;
  Deadline wrap(0xfffffff0);
  if (wrap.expired(1483) || !wrap.expired(1484)) return false;
  ClientSpan c{};
  c.accept(100);
  if(c.wait(300)!=200 || c.occupied(300)!=200) return false;
  c.firstByte(450);
  if(c.wait(800)!=350 || c.occupied(800)!=700) return false;
  c.accept(900);
  return c.wait(5000901)==5000001 && c.occupied(5000901)==5000001;
}
static_assert(samples(), "wait, timeout, drip, wrap, reuse");
constexpr bool slowOta(unsigned bytes, unsigned end) {
  Deadline d(0);
  d.otaBody(bytes);
  if (d.expired(4499) || !d.expired(4500)) return false;
  for (unsigned t=4000; t<end; t+=4000) {
    if (d.expired(t)) return false;
    d.progress(t);
  }
  return !d.expired(end-1) && d.expired(end);
}
static_assert(slowOta(768,13000) && slowOta(16640,24000), "bounded OTA body");
''')
# 检查实际链接的副本，防止升级 SDK 后编译绕过适配。尾行缺失时即使已经收到 END 也不能提交。
build = root / 'firmware/.pio/build/esp32dev_16mb'
parser = (build / 'ClockParsing.cpp').read_text('utf8')
link = (build / 'firmware.map').read_text('utf8', errors='replace')
assert 'libWebServer.a(ClockParsing.cpp.o)' in link and 'libWebServer.a(Parsing.cpp.o)' not in link
assert 'client.readStringUntil' not in parser and 'while(!client.available()' not in parser
assert 'return clock_http::readByte(client, receiveDeadline, receiveClock);' in parser
assert parser.count('receiveDeadline = clock_http::Deadline(millis());') == 1
assert parser.count('if (_currentUri == "/api/ota/chunk") receiveDeadline.otaBody(_clientContentLength);') == 1
assert 'if (!_parseForm(client, boundaryStr, _clientContentLength)) {\n        return false;' in parser
tail = parser.split('status = UPLOAD_FILE_END;', 1)[1].split('if (line == "--")', 1)[0]
assert tail.count('return _currentUpload ? _parseFormUploadAborted() : false;') == 2
ota = (root / 'firmware/src/ota/ota_service.cpp').read_text('utf8').split('void OtaService::receiveChunk')[1].split('void OtaService::commitChunk')[0]
assert 'UPLOAD_FILE_ABORTED' in ota and 'Part::Invalid' in ota
assert not any(key in ota for key in ('Update.', 'lastActivity_', 'writtenBytes_', 'failUpload('))
image = (root / 'dist/firmware.bin').read_bytes()
for text in ('首字节等待', '连接占用', '首字节超时', '首字节前断开'):
    assert (text.encode() in image) == (b'/diag\0' in image)
print('PASS: HTTP 等待、占用、断流、滴流、回绕、分片中止路径和解析单元链接')

"""用交叉编译器在编译期检查统计边界。用法：python -X utf8 tests/test_latency.py。"""
import os
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
core = Path(os.environ.get('PLATFORMIO_CORE_DIR') or root / '.pio-core')
compiler = core / 'packages/toolchain-xtensa-esp32/bin' / ('xtensa-esp32-elf-g++' + ('.exe' if os.name == 'nt' else ''))
include = root / 'firmware/include'
assert (include / 'latency_stats.h').exists(), '未实现耗时统计'
# 低于阈值不占事件槽；满环覆盖最老事件，累计值不能在 32 位溢出。
subprocess.run([str(compiler), '-std=c++14', '-fsyntax-only', '-x', 'c++', '-I' + str(include), '-'], check=True, input=b'''
#include "latency_stats.h"
using namespace latency;
constexpr bool check() {
  Stats s{};
  s.add(Loop,99999,1);
  if(s.used || s.rows[Loop].count!=1) return false;
  s.add(Loop,100000,2);
  if(s.used!=1 || s.rows[Loop].average()!=99999) return false;
  for(int i=0;i<17;i++) s.add(Read,300000000+i,i+3);
  return s.used==16 && s.recent(0).at==19 && s.recent(15).at==4 &&
    s.rows[Read].average()==300000008 && s.rows[Read].peak==300000016 &&
    s.rows[Write].average()==0 && s.rows[Loop].last==100000;
}
static_assert(check(), "timing");
''')
image = (root / 'dist/firmware.bin').read_bytes()
assert (b'/diag\0' in image) == ('响应诊断'.encode() in image)
print('PASS: 诊断阈值、累计、环形覆盖和镜像路由一致性')

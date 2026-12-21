"""通过 Xtensa 常量求值测试采样协议，不访问设备。参数 PLATFORMIO_CORE_DIR 可选；示例 python tests/test_dht.py。"""
import os
import subprocess
from pathlib import Path

root = Path(__file__).resolve().parents[1]
core = Path(os.environ.get('PLATFORMIO_CORE_DIR', root / '.pio-core'))
compiler = core / 'packages/toolchain-xtensa-esp32/bin' / ('xtensa-esp32-elf-g++.exe' if os.name == 'nt' else 'xtensa-esp32-elf-g++')
assert (root / 'firmware/include/hardware/dht_logic.h').exists(), '缺少 GPIO32 帧解码和回退逻辑'
probe = r'''
#include "hardware/board_pins.h"
#include "hardware/dht_logic.h"
using namespace dht;
static_assert(CLOCK_DHT_PIN == 32, "pin");
constexpr uint8_t eleven[] = {65, 0, 23, 4, 92};
constexpr uint8_t cold[] = {2, 138, 128, 55, 67};
constexpr uint8_t broken[] = {2, 138, 128, 55, 68};
constexpr uint8_t zero[5] = {};
constexpr uint8_t wet[] = {3,233,0,10,246};
static_assert(decode(eleven).type == 11 && decode(eleven).temp == 234 && decode(eleven).rh == 650, "11");
static_assert(decode(cold).type == 22 && decode(cold).temp == -55 && decode(cold).rh == 650, "22 negative");
static_assert(!decode(broken).type && !decode(zero).type && !decode(wet).type, "bad frames");
static_assert(startMs(0,false)==2 && startMs(0,true)==18 && startMs(11,false)==18, "probe");
static_assert(source(true,true,true)==Source::Bme && source(false,true,true)==Source::Dht, "priority");
static_assert(source(false,false,true)==Source::Aht && source(false,false,false)==Source::Bmp, "fallback");
'''
subprocess.run([str(compiler.resolve()), '-std=c++14', '-x', 'c++', '-Iinclude', '-fsyntax-only', '-'],
               cwd=root/'firmware', input=probe, text=True, check=True)
print('PASS: GPIO32、两种 DHT 帧、负温、校验、越界、探测和采集优先级')

"""离线验证 Wi-Fi 列表及网络管理器的持久化约束，不接触设备。

参数：PLATFORMIO_CORE_DIR 可指定已有工具链目录。
示例：python -X utf8 tests/test_wifi_profiles.py
"""
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_profiles() -> None:
    # 编译期直接执行固件的增删和轮换逻辑，避免 Python 镜像与实际实现脱节。
    core = Path(os.environ.get('PLATFORMIO_CORE_DIR', ROOT / '.pio-core')).resolve()
    compiler = core / 'packages/toolchain-xtensa-esp32/bin/xtensa-esp32-elf-g++'
    if os.name == 'nt':
        compiler = compiler.with_suffix('.exe')
    assert (ROOT / 'firmware/include/net/wifi_profiles.h').is_file(), '尚未实现多网络配置'
    probe = r'''
#include "net/wifi_profiles.h"
constexpr bool exercise() {
  net::WifiProfiles p{};
  if (!p.valid() || p.find("none") != -1 || p.upsert("", "", false)) return false;
  if (p.upsert("A", "short", false) || p.upsert("123456789012345678901234567890123", "", false)) return false;
  if (!p.upsert("A", "12345678", false) || !p.upsert("B", "", false)) return false;
  if (!p.upsert("C", "", false) || !p.upsert("D", "", false) || !p.upsert("E", "", false)) return false;
  if (p.upsert("F", "", false) || !p.upsert("A", "", true) || p.entries[0].password[0] != '1') return false;
  if (!p.upsert("A", "", false) || p.entries[0].password[0] || p.entries[0].password[1]) return false;
  p.preferred = 3;
  if (p.count != 5 || p.next(4) != 0 || p.next(3) != 4 || !p.valid()) return false;
  p.erase(1);
  if (p.preferred != 2 || p.find("D") != 2 || p.find("B") != -1 || p.entries[4].ssid[0]) return false;
  p.erase(2);
  if (p.preferred != 0 || !p.valid()) return false;
  while (p.count) p.erase(0);
  if (!p.valid() || p.preferred != 0) return false;
  p.count = 6;
  if (p.valid()) return false;
  p.count = 1;
  if (p.valid()) return false;
  return true;
}
static_assert(exercise(), "Wi-Fi profile invariants");
'''
    subprocess.run([str(compiler), '-std=c++14', '-x', 'c++', '-Iinclude', '-fsyntax-only', '-'],
                   input=probe, text=True, encoding='utf-8', cwd=ROOT / 'firmware', check=True)


def test_network_contract() -> None:
    source = (ROOT / 'firmware/src/net/network_manager.cpp').read_text(encoding='utf-8')
    assert 'delay(' not in source and 'WiFi.setAutoReconnect(false)' in source
    assert '"ssid"' in source and '"pass"' in source and 'ESP_ERR_NVS_NOT_FOUND' in source
    assert 'nvs_set_blob' in source and 'nvs_commit' in source
    assert 'kApAutoReopenMs' in source and 'kApAutoCloseMs' in source
    assert all('password' not in line.lower() for line in source.splitlines() if 'Serial.' in line)


if __name__ == '__main__':
    test_profiles()
    test_network_contract()
    print('PASS: Wi-Fi 列表增删、容量、凭据更新、轮换和持久化源码约束')

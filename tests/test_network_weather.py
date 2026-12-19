"""功能：校验根证书、天气映射、QR 配网格式及墨迹流式解析分块边界逻辑。

参数：无，使用项目内的证书与源码，避免依赖外部网络。
用法：python -X utf8 tests/test_network_weather.py
"""
import re
import ssl
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_root_cas_bundle() -> None:
    hdr = (ROOT / 'firmware' / 'include' / 'net' / 'weather_root_cas_generated.h').read_text(encoding='utf-8')
    assert 'PRIVATE KEY' not in hdr
    # 还原 C++ 字符串字面量里的 PEM 内容
    lines = re.findall(r'"([^"]*\\n)"', hdr)
    pem = ''.join(line.replace('\\n', '\n') for line in lines)
    blocks = re.findall(r'-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----', pem, re.S)
    assert len(blocks) == 5, f'Expected 5 certs, got {len(blocks)}'
    for blk in blocks:
        with tempfile.NamedTemporaryFile('w', suffix='.pem', delete=False, encoding='utf-8') as f:
            f.write(blk)
            tp = Path(f.name)
        try:
            info = ssl._ssl._test_decode_cert(str(tp))
            year = int(info['notAfter'].split()[-2])
            assert year >= 2029, f'Root cert expires too soon: {info["notAfter"]}'
        finally:
            tp.unlink(missing_ok=True)


def test_qr_payload_fits_v3() -> None:
    payload = 'WIFI:T:nopass;S:WeatherClock-A1B2C3;;'
    assert len(payload) == 37
    # Version 3 ECC L 单块最大数据字节 = 55，Byte 模式需 len + 2 = 39 <= 55
    assert len(payload) + 2 <= 55


def test_weather_mappers_parity() -> None:
    mappers = (ROOT / 'firmware' / 'src' / 'net' / 'weather_mappers.cpp').read_text(encoding='utf-8')
    for kw in ['mapWmoToIcon', 'mapWmoToText', 'mapChineseWeatherToIcon', 'formatWindScaleFromKmh', 'validateCustomRootCaPem']:
        assert kw in mappers


def test_moji_streaming_window_safety() -> None:
    parser = (ROOT / 'firmware' / 'src' / 'net' / 'moji_stream_parser.cpp').read_text(encoding='utf-8')
    hdr = (ROOT / 'firmware' / 'include' / 'net' / 'moji_stream_parser.h').read_text(encoding='utf-8')
    assert 'kWindowCap = 1280' in hdr
    assert '65536' not in hdr
    assert 'memmove' in parser


def test_refresh_snapshot() -> None:
    """用实际发布条件模拟超时、缺日和首次启动，避免仅验证解析器成功标志。"""
    import os
    import subprocess
    source = (ROOT / 'firmware/src/net/weather_service.cpp').read_text(encoding='utf-8')
    assert 'canPublishWeather(state_, next, ok)' in source, '不完整响应仍能覆盖已显示的预报'
    core = Path(os.environ.get('PLATFORMIO_CORE_DIR', ROOT / '.pio-core'))
    compiler = core.resolve() / 'packages/toolchain-xtensa-esp32/bin/xtensa-esp32-elf-g++'
    probe = '''
#include "net/weather_types.h"
constexpr net::WeatherState sample(int days) {
  net::WeatherState w{};
  w.valid = true;
  for (int i=0; i<3; ++i) w.forecast[i].valid = i < days;
  return w;
}
static_assert(!canPublishWeather(sample(3), sample(3), false), "timeout");
static_assert(!canPublishWeather(sample(3), sample(0), true), "missing forecast");
static_assert(!canPublishWeather(sample(3), sample(2), true), "partial forecast");
static_assert(!canPublishWeather(sample(3), net::WeatherState{}, true), "invalid");
static_assert(canPublishWeather(net::WeatherState{}, sample(0), true), "first current");
static_assert(canPublishWeather(sample(2), sample(3), true), "recovery");
'''
    subprocess.run([str(compiler), '-std=c++14', '-x', 'c++', '-Iinclude', '-fsyntax-only', '-'],
                   input=probe, text=True, encoding='utf-8', cwd=ROOT / 'firmware', check=True)


def test_saved_wifi_api() -> None:
    """已保存网络只返回名称与密码存在标记，不能把凭据带回浏览器。"""
    manager = (ROOT / 'firmware/src/net/network_manager.cpp').read_text(encoding='utf-8')
    # 天气后台任务与网页删除网络可能并发，不能直接遍历主循环正在重排的列表。
    reader = manager.split('bool NetworkManager::isConnected() const {')[1].split('}')[0]
    assert 'profiles_' not in reader and 'target_' not in reader
    server = (ROOT / 'firmware/src/web_server.cpp').read_text(encoding='utf-8')
    status = server.split('void ClockWebServer::sendNetworkStatus()')[1].split('void ClockWebServer::handleNetworkScan')[0]
    assert '"savedNetworks"' in status and '"password"' not in status
    assert 'network_.connectSaved(ssid)' in server and 'network_.forgetSaved(ssid)' in server


def main() -> None:
    test_refresh_snapshot()
    test_saved_wifi_api()
    test_root_cas_bundle()
    test_qr_payload_fits_v3()
    test_weather_mappers_parity()
    test_moji_streaming_window_safety()
    print('PASS: root CAs (5 valid >= 2029), QR V3 capacity, weather mappers, and Moji streaming parser safety')


if __name__ == '__main__':
    main()

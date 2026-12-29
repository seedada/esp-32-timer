"""功能：校验根证书、天气映射、QR 配网格式及腾讯地区配置与日预报。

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
    payload = 'WIFI:T:nopass;S:WeatherClock-000000;;'
    assert len(payload) == 37
    # Version 3 ECC L 单块最大数据字节 = 55，Byte 模式需 len + 2 = 39 <= 55
    assert len(payload) + 2 <= 55


def test_weather_mappers_parity() -> None:
    mappers = (ROOT / 'firmware' / 'src' / 'net' / 'weather_mappers.cpp').read_text(encoding='utf-8')
    for kw in ['mapWmoToIcon', 'mapWmoToText', 'mapChineseWeatherToIcon', 'formatWindScaleFromKmh', 'validateCustomRootCaPem']:
        assert kw in mappers


def test_tencent_parser() -> None:
    """无参数；直接运行本脚本时优先执行本机样本，无本机编译器则只检查目标平台语法。"""
    import os
    import shutil
    import subprocess
    fw = ROOT / 'firmware'
    includes = ['-Iinclude', '-I.pio/libdeps/esp32dev_16mb/ArduinoJson/src']
    args = ['-std=c++14', *includes, '../tests/tencent_weather.cpp', 'src/net/tencent_weather.cpp']
    compiler = shutil.which('g++') or shutil.which('clang++')
    if not compiler:
        core = Path(os.environ.get('PLATFORMIO_CORE_DIR', ROOT / '.pio-core'))
        xtensa = core.resolve() / 'packages/toolchain-xtensa-esp32/bin/xtensa-esp32-elf-g++'
        subprocess.run([str(xtensa), *args, '-fsyntax-only'], cwd=fw, check=True)
        print('SKIP: 无本机 C++ 编译器，腾讯 JSON 样本仅交叉编译，未执行')
        return
    # 只链接不依赖 Arduino 和 mbedTLS 的真实映射，避免在测试中复制图标规则。
    source = (fw / 'src/net/weather_mappers.cpp').read_text(encoding='utf-8')
    mappings = source[source.index('ui::WeatherIconId mapChinese'):source.index('bool validateCustom')]
    unit = '#include <cstdio>\n#include <cstring>\n#include "net/weather_types.h"\nnamespace net {\n' + mappings + '}'
    with tempfile.TemporaryDirectory() as folder:
        exe = Path(folder) / 'weather.exe'
        subprocess.run([compiler, *args, '-x', 'c++', '-', '-o', str(exe)], cwd=fw,
                       input=unit, encoding='utf-8', check=True)
        subprocess.run([str(exe)], check=True)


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
static_assert(net::storedProvider(2) == net::WeatherProvider::Tencent, "migration");
static_assert(net::storedProvider(3) == net::WeatherProvider::Tencent, "reload");
static_assert(net::storedProvider(1) == net::WeatherProvider::Amap, "amap");
static_assert(net::storedProvider(0) == net::WeatherProvider::OpenMeteo, "default");
static_assert(net::queryByte(0xe5, 0) == '%' && net::queryByte(0xe5, 1) == 'E' &&
              net::queryByte(0xe5, 2) == '5', "UTF-8 encoding");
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


def test_weather_settings() -> None:
    """无参数；随本脚本运行，防止读取、保存和刷新共用的响应再次带出城市页地址。"""
    import subprocess
    server = (ROOT / 'firmware/src/web_server.cpp').read_text(encoding='utf-8')
    response = server.split('String ClockWebServer::buildWeatherStateJson() const {')[1].split('return body;')[0]
    for field in ('tencentProvince', 'tencentCity', 'tencentCounty'):
        assert f'"{field}"' in response, field
    assert '"amapKey"' not in response and '"amapKeyMask"' in response
    service = (ROOT / 'firmware/src/net/weather_service.cpp').read_text(encoding='utf-8')
    assert 'prefs.getString("moji_url"' not in service and 'prefs.remove("moji_url")' in service
    assert service.index('revision != configRevision_') < service.index('canPublishWeather(state_')
    # 直接加载网页服务模块，不启动监听端口；任何误发的请求都会让测试失败。
    probe = r'''
import assert from 'node:assert/strict';
import { createServer } from 'vite';
globalThis.fetch = () => { throw Error('禁止访问设备'); };
const vite = await createServer({
  configFile: false, envFile: false, define: { __FIRMWARE_VERSION__: JSON.stringify('test') },
  optimizeDeps: { noDiscovery: true }, server: { middlewareMode: true, hmr: false, watch: null },
});
try {
  const api = await vite.ssrLoadModule('/src/services/networkApi.ts');
  // 预览中的名称、二维码和模拟重连必须指向同一套演示数据，不能混入真实网络配置。
  const net = await api.togglePortalQr(true, true);
  assert.equal(net.ip, '192.0.2.100');
  assert.equal(net.apIp, '192.168.4.1');
  assert.equal(net.apSsid, 'WeatherClock-000000');
  assert.equal(net.qrPayload, `WIFI:T:nopass;S:${net.apSsid};;`);
  const scan = await api.scanWifiNetworks(true);
  assert.ok(scan.networks.every(item => item.ssid.startsWith('Demo-')));
  assert.ok(net.savedNetworks.every(saved => scan.networks.some(item => item.ssid === saved.ssid)));
  const base = { provider: 'tencent', cityName: '北京', latitude: 39.9, longitude: 116.4 };
  const save = changes => api.saveWeatherConfig({...base, ...changes}, true);
  await assert.rejects(save({tencentProvince: '四川', tencentCity: ''}));
  const saved = await save({tencentProvince:' 四川 ', tencentCity:'成都', tencentCounty:'成华区'});
  assert.equal(saved.config.tencentProvince, '四川');
  assert.equal(saved.state.cityName, '成华区');
  for (const name of ['中'.repeat(22), 'A\nB', ' ']) await assert.rejects(save({tencentCity:name}));
  const amap = await save({provider:'amap', amapKey:'private-marker'});
  assert.equal(JSON.stringify(amap).includes('private-marker'), false);
  assert.equal((await save({provider:'openmeteo'})).config.tencentCounty, '成华区');
  assert.equal((await save({tencentCounty:''})).state.cityName, '成都');
  const refreshed = await api.triggerWeatherRefresh(true);
  assert.equal(refreshed.config.tencentCounty, '');
  assert.equal(refreshed.config.hasAmapKey, true);
} finally { await vite.close(); }
'''
    subprocess.run(['node', '--input-type=module', '-'], input=probe, encoding='utf-8', cwd=ROOT / 'web', check=True)


def main() -> None:
    test_weather_settings()
    test_refresh_snapshot()
    test_saved_wifi_api()
    test_root_cas_bundle()
    test_qr_payload_fits_v3()
    test_weather_mappers_parity()
    test_tencent_parser()
    print('PASS: root CAs, QR V3 capacity, weather mappers and Tencent settings')


if __name__ == '__main__':
    main()

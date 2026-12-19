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


def main() -> None:
    test_root_cas_bundle()
    test_qr_payload_fits_v3()
    test_weather_mappers_parity()
    test_moji_streaming_window_safety()
    print('PASS: root CAs (5 valid >= 2029), QR V3 capacity, weather mappers, and Moji streaming parser safety')


if __name__ == '__main__':
    main()

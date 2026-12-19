"""功能：从本机 certifi 受信任根证书库提取 5 张天气源长期根证书，生成 firmware/include/net/weather_root_cas_generated.h。

参数：--verify-live 同时发起只读 TLS 握手校验 3 个天气源域名均能被这 5 张根证书验证通过。
用法：python -X utf8 firmware/tools/generate_root_cas.py --verify-live
原因：仅内嵌长期根证书（有效期至 2029–2040），不绑定易过期的叶证书，避免依赖 LittleFS 文件且保持单文件升级。
"""
import argparse
import re
import socket
import ssl
import tempfile
from pathlib import Path

ROOT_SPECS = [
    ('ISRG Root X1', lambda s: s.get('commonName') == 'ISRG Root X1'),
    ('ISRG Root X2', lambda s: s.get('commonName') == 'ISRG Root X2'),
    ('GlobalSign Root CA - R3', lambda s: s.get('organizationalUnitName') == 'GlobalSign Root CA - R3'),
    ('GlobalSign Root CA - R6', lambda s: s.get('organizationalUnitName') == 'GlobalSign Root CA - R6'),
    ('DigiCert Global Root G2', lambda s: s.get('commonName') == 'DigiCert Global Root G2'),
]

LIVE_HOSTS = [
    'api.open-meteo.com',
    'restapi.amap.com',
    'tianqi.moji.com',
]


def load_cert_subject(pem: str) -> tuple[dict[str, str], str]:
    with tempfile.NamedTemporaryFile('w', suffix='.pem', delete=False, encoding='utf-8') as f:
        f.write(pem)
        temp_path = Path(f.name)
    try:
        info = ssl._ssl._test_decode_cert(str(temp_path))
        subject = dict(item[0] for item in info.get('subject', ()))
        return subject, str(info.get('notAfter', ''))
    finally:
        temp_path.unlink(missing_ok=True)


def generate_root_cas(project_root: Path | None = None, verify_live: bool = False) -> dict:
    import certifi

    root = project_root or Path(__file__).resolve().parents[2]
    pem_text = Path(certifi.where()).read_text(encoding='utf-8')
    blocks = re.findall(r'-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----', pem_text, re.S)

    selected: list[tuple[str, str, str]] = []
    for label, matcher in ROOT_SPECS:
        matched = None
        for blk in blocks:
            subject, not_after = load_cert_subject(blk)
            if matcher(subject):
                matched = (label, blk.strip(), not_after)
                break
        if not matched:
            raise RuntimeError(f'在 certifi 中未找到根证书：{label}')
        selected.append(matched)

    combined_pem = '\n'.join(blk for _, blk, _ in selected) + '\n'
    if 'PRIVATE KEY' in combined_pem:
        raise RuntimeError('严禁包含私钥')

    live_results = {}
    if verify_live:
        ctx = ssl.create_default_context(cadata=combined_pem)
        for host in LIVE_HOSTS:
            with socket.create_connection((host, 443), timeout=10) as sock:
                with ctx.wrap_socket(sock, server_hostname=host) as ssock:
                    cert = ssock.getpeercert()
                    live_results[host] = str(cert.get('notAfter', ''))
                    print(f'TLS OK: {host} (leaf notAfter={live_results[host]})')

    lines = [
        '// 由 firmware/tools/generate_root_cas.py 自动生成，请勿手工修改。',
        '#pragma once',
        '#include <stddef.h>',
        '',
        'namespace net {',
        '',
        '/** 功能：内置 5 张长期根证书集合（Open-Meteo / 高德 / 墨迹），不绑定叶证书。 */',
        'constexpr const char* kWeatherRootCasPem =',
    ]
    for label, blk, not_after in selected:
        lines.append(f'    // {label} (notAfter: {not_after})')
        for row in blk.splitlines():
            lines.append(f'    "{row}\\n"')
    lines[-1] = lines[-1] + ';'
    lines.extend([
        '',
        f'constexpr size_t kWeatherRootCasCount = {len(selected)}U;',
        '',
        '}  // namespace net',
        '',
    ])

    out_path = root / 'firmware' / 'include' / 'net' / 'weather_root_cas_generated.h'
    out_path.parent.mkdir(parents=True, exist_ok=True)
    new_text = '\n'.join(lines)
    if not out_path.exists() or out_path.read_text(encoding='utf-8') != new_text:
        out_path.write_text(new_text, encoding='utf-8', newline='\n')

    print(f'Generated root CA bundle: {len(selected)} certs, {len(combined_pem)} B -> {out_path.name}')
    return {
        'count': len(selected),
        'bytes': len(combined_pem),
        'certs': [{'label': l, 'notAfter': n} for l, _, n in selected],
        'live_verified': live_results,
    }


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--verify-live', action='store_true')
    args = parser.parse_args()
    generate_root_cas(verify_live=args.verify_live)

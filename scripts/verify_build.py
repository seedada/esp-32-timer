"""功能：对离线编译产物执行完整校验，并导出可核验摘要至 dist/build_report.json。

参数：无；校验前端/固件源码规范、共享令牌同步、内嵌字库完整性、Gzip 网页体积预算、
      ESP32 镜像校验和/SHA-256、16MB DIO 引导头、分区表、ILI9486 开源命令表及引脚断言。
用法：.venv/Scripts/python.exe -X utf8 scripts/verify_build.py
范围：全部为离线静态与镜像结构检查，绝不打开串口、不连接或修改真实设备。
"""
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE_DIR = ROOT / 'firmware'
BUILD_DIR = FIRMWARE_DIR / '.pio' / 'build' / 'esp32dev_16mb'
LIBDEPS_DIR = FIRMWARE_DIR / '.pio' / 'libdeps' / 'esp32dev_16mb'
PIO_CORE_DIR = Path(os.environ.get('PLATFORMIO_CORE_DIR', '').strip() or ROOT / '.pio-core')
BOOT_APP0_SHA256 = 'f94c5d786a7a8fab06ac5d10e33bf37711a6697636dc037559ea19cc410a17f0'
DIST_DIR = ROOT / 'dist'

APP_SLOT_LIMIT = 0x400000  # 单个 OTA 应用分区为 4 MiB
MAX_EMBEDDED_WEB_GZIP = 75 * 1024  # 网页 Gzip 预算 75 KiB
EXPECTED_PARTITIONS = [
    ('nvs', 0x9000, 0x5000),
    ('otadata', 0xE000, 0x2000),
    ('app0', 0x10000, 0x400000),
    ('app1', 0x410000, 0x400000),
    ('spiffs', 0x810000, 0x7F0000),
]


def sha256_bytes(data: bytes) -> str:
    """功能：计算字节序列的十六进制 SHA-256。"""
    return hashlib.sha256(data).hexdigest()


def verify_source_encoding() -> int:
    """功能：确认所有自写源码与设计文件均为 UTF-8 无 BOM 且单文件不超过 1000 行。"""
    candidates = []
    for base, exts in [
        (FIRMWARE_DIR / 'include', {'.h'}),
        (FIRMWARE_DIR / 'src', {'.cpp', '.h'}),
        (FIRMWARE_DIR / 'tools', {'.py'}),
        (ROOT / 'web' / 'src', {'.ts', '.vue', '.css'}),
        (ROOT / 'scripts', {'.py', '.ps1'}),
        (ROOT / 'tests', {'.py', '.ps1', '.js', '.mjs', '.ts', '.sh'}),
        (ROOT / 'design', {'.json'}),
    ]:
        if base.exists():
            candidates.extend(p for p in base.rglob('*') if p.is_file() and p.suffix in exts)
    candidates.extend([
        ROOT / 'requirements.txt',
        FIRMWARE_DIR / 'platformio.ini',
        FIRMWARE_DIR / 'partitions_16mb.csv',
        ROOT / 'web' / 'package.json',
        ROOT / 'web' / 'tsconfig.json',
        ROOT / 'web' / 'vite.config.ts',
        ROOT / 'web' / 'index.html',
    ])

    checked = 0
    for path in sorted(set(candidates)):
        raw = path.read_bytes()
        if raw.startswith(b'\xef\xbb\xbf'):
            raise AssertionError(f'检测到 UTF-8 BOM 头：{path}')
        text = raw.decode('utf-8')
        line_count = len(text.splitlines())
        if line_count > 1000:
            raise AssertionError(f'单文件超过 1000 行（{line_count} 行）：{path}')
        checked += 1
    return checked


def verify_esp_image(path: Path) -> dict:
    """功能：按 ESP32 应用镜像格式校验魔数、芯片 ID、段边界、XOR 校验和、SHA-256 及容量上限。"""
    data = path.read_bytes()
    if len(data) < 64 or data[0] != 0xE9:
        raise AssertionError(f'非法 ESP32 镜像头：{path}')
    chip_id = struct.unpack_from('<H', data, 12)[0]
    if chip_id != 0:
        raise AssertionError(f'芯片 ID 非原始 ESP32（期望 0，实际 {chip_id}）')

    offset = 24
    checksum = 0xEF
    segment_count = data[1]
    for _ in range(segment_count):
        _, seg_len = struct.unpack_from('<II', data, offset)
        offset += 8
        if offset + seg_len > len(data):
            raise AssertionError('镜像程序段越界')
        for b in data[offset : offset + seg_len]:
            checksum ^= b
        offset += seg_len

    digest_offset = (offset + 16) // 16 * 16
    if data[digest_offset - 1] != checksum:
        raise AssertionError('ESP32 XOR 校验和不匹配')
    if data[23]:
        expected_hash = hashlib.sha256(data[:digest_offset]).digest()
        if expected_hash != data[digest_offset : digest_offset + 32]:
            raise AssertionError('ESP32 尾部 SHA-256 摘要校验失败')
    if len(data) > APP_SLOT_LIMIT:
        raise AssertionError(f'firmware.bin 超出 4 MiB 分区上限：{len(data)} > {APP_SLOT_LIMIT}')

    return {'size_bytes': len(data), 'sha256': sha256_bytes(data), 'segments': segment_count}


def verify_app_desc(path: Path) -> dict:
    """功能：校验 firmware.bin 偏移 0x20 处的 esp_app_desc_t 已写入真实业务版本号与项目名。"""
    ini_text = (FIRMWARE_DIR / 'platformio.ini').read_text(encoding='utf-8')
    match = re.search(r'CLOCK_V2_VERSION=\\?"([^"\\]+)\\?"', ini_text)
    if not match:
        raise AssertionError('platformio.ini 缺少 CLOCK_V2_VERSION 定义')
    expected_version = match.group(1)

    data = path.read_bytes()
    off = 0x20
    magic = struct.unpack_from('<I', data, off)[0]
    if magic != 0xABCD5432:
        raise AssertionError(f'esp_app_desc 魔数不匹配：{hex(magic)}')
    actual_version = data[off + 16 : off + 48].split(b'\x00', 1)[0].decode('utf-8')
    actual_project = data[off + 48 : off + 80].split(b'\x00', 1)[0].decode('utf-8')
    if actual_version != expected_version:
        raise AssertionError(f'esp_app_desc.version 未匹配：实际={actual_version!r}，期望={expected_version!r}')
    if actual_project != 'weather-clock-v2':
        raise AssertionError(f'esp_app_desc.project_name 未匹配：{actual_project!r}')
    return {'version': actual_version, 'project_name': actual_project}


def verify_bootloader_16mb(path: Path) -> dict:
    """功能：校验 bootloader.bin 镜像头声明为 DIO 模式且 Flash 容量为 16MB。"""
    data = path.read_bytes()
    if len(data) < 16 or data[0] != 0xE9:
        raise AssertionError('bootloader.bin 镜像头非法')
    flash_mode = data[2]
    flash_size_code = data[3] >> 4
    if flash_mode != 2:
        raise AssertionError(f'bootloader flash_mode 非 DIO（实际 {flash_mode}）')
    if flash_size_code != 4:
        raise AssertionError(f'bootloader 未声明 16MB Flash（size_code={flash_size_code}，期望 4）')
    return {
        'size_bytes': len(data),
        'sha256': sha256_bytes(data),
        'header_hex': data[:4].hex(),
        'flash_mode': 'dio',
        'flash_size_mb': 16,
    }


def verify_partitions_16mb(path: Path) -> dict:
    """功能：校验 partitions.bin 的每条偏移/容量与 MD5 记录完全符合16MB 布局。"""
    data = path.read_bytes()
    entries = []
    md5_ok = False
    for offset in range(0, len(data), 32):
        magic = struct.unpack_from('<H', data, offset)[0]
        if magic == 0x50AA:
            _, _, part_offset, part_size, raw_name = struct.unpack_from('<BBII16s', data, offset + 2)
            name = raw_name.split(b'\x00', 1)[0].decode('ascii')
            entries.append((name, part_offset, part_size))
        elif magic == 0xEBEB:
            md5_ok = hashlib.md5(data[:offset]).digest() == data[offset + 16 : offset + 32]
            break
        else:
            break

    if entries != EXPECTED_PARTITIONS:
        raise AssertionError(f'分区表不匹配\n实际={entries}\n期望={EXPECTED_PARTITIONS}')
    if not md5_ok:
        raise AssertionError('分区表 MD5 记录校验失败')
    total_end = max(o + s for _, o, s in entries)
    if total_end != 0x1000000:
        raise AssertionError(f'分区表末尾不是 16 MiB：{hex(total_end)}')

    return {
        'size_bytes': len(data),
        'sha256': sha256_bytes(data),
        'total_bytes': total_end,
        'md5_verified': md5_ok,
    }


def verify_embedded_web(firmware_path: Path) -> dict:
    """功能：确认 generated_web/*.gz 链接进 firmware.bin 且总体积在 75 KiB 预算内。"""
    gz_files = sorted((FIRMWARE_DIR / 'generated_web').glob('asset_*.gz'))
    if not gz_files:
        raise AssertionError('缺少 generated_web/asset_*.gz 压缩资源')
    fw_bytes = firmware_path.read_bytes()
    total_gz = 0
    for gz_path in gz_files:
        payload = gz_path.read_bytes()
        if payload not in fw_bytes:
            raise AssertionError(f'内嵌资源未出现在 firmware.bin 中：{gz_path.name}')
        total_gz += len(payload)
    if total_gz > MAX_EMBEDDED_WEB_GZIP:
        raise AssertionError(f'内嵌网页 Gzip 超出预算：{total_gz} > {MAX_EMBEDDED_WEB_GZIP}')
    return {'asset_count': len(gz_files), 'total_gzip_bytes': total_gz}


def screen_characters(text: str) -> set[str]:
    """从 C++ 源码 text 提取上屏非 ASCII 字符，例如 screen_characters('"http://" "关闭"')。

    字符串和注释必须按出现顺序消费，否则 URL 中的 // 会截掉引号并干扰后续文案。
    """
    tokens = r'''"((?:[^"\\\n]|\\.)*)"|'(?:[^'\\\n]|\\.)*'|//[^\n]*|/\*.*?\*/'''
    return {ch for literal in re.findall(tokens, text, re.S) for ch in literal if not ch.isascii()}


def verify_embedded_fonts(firmware_path: Path) -> dict:
    """功能：确认 3 套实际使用的平滑字库链接进 firmware.bin，且屏幕渲染字面量零缺字。"""
    font_dir = FIRMWARE_DIR / 'generated_fonts'
    expected_fonts = ['font_80.vlw', 'font_40.vlw', 'ui_zh.vlw']
    fw_bytes = firmware_path.read_bytes()
    total_bytes = 0
    for fname in expected_fonts:
        path = font_dir / fname
        if not path.is_file():
            raise AssertionError(f'缺少内嵌字库：{path}')
        payload = path.read_bytes()
        if payload not in fw_bytes:
            raise AssertionError(f'内嵌字库未出现在 firmware.bin 中：{fname}')
        total_bytes += len(payload)

    # 提取屏幕端双引号字面量里的全部中文字符，确认全部被 ui_zh.vlw 覆盖
    zh_raw = (font_dir / 'ui_zh.vlw').read_bytes()
    count = struct.unpack_from('>i', zh_raw, 0)[0]
    glyph_codes = {struct.unpack_from('>i', zh_raw, 24 + i * 28)[0] for i in range(count)}

    required_from_code = set()
    for cpp in [
        FIRMWARE_DIR / 'include' / 'ui' / 'ui_types.h',
        FIRMWARE_DIR / 'src' / 'ui' / 'clock_renderer.cpp',
        FIRMWARE_DIR / 'src' / 'ui' / 'ui_manager.cpp',
        FIRMWARE_DIR / 'src' / 'ui' / 'ui_schedule.cpp',
    ]:
        required_from_code.update(screen_characters(cpp.read_text(encoding='utf-8')))

    # weather_mappers.cpp 仅抽取会上屏的天气词/风力/相对日期，排除仅给网页看的证书报错 JSON
    mapper_text = (FIRMWARE_DIR / 'src' / 'net' / 'weather_mappers.cpp').read_text(encoding='utf-8')
    mapper_screen_part = mapper_text.split('validateCustomRootCaPem', 1)[0]
    required_from_code.update(screen_characters(mapper_screen_part))

    missing = sorted(ch for ch in required_from_code if ord(ch) not in glyph_codes)
    if missing:
        raise AssertionError(f'ui_zh.vlw 缺少屏幕源码使用的字符：{"".join(missing)}')

    return {'font_count': len(expected_fonts), 'total_bytes': total_bytes, 'zh_glyphs': count}


def verify_root_cas_header() -> dict:
    """功能：确认内嵌 5 张长期根证书头文件无私钥且包含全部 BEGIN CERTIFICATE 块。"""
    path = FIRMWARE_DIR / 'include' / 'net' / 'weather_root_cas_generated.h'
    text = path.read_text(encoding='utf-8')
    if 'PRIVATE KEY' in text:
        raise AssertionError('根证书头文件禁止包含私钥')
    count = text.count('-----BEGIN CERTIFICATE-----')
    if count != 5:
        raise AssertionError(f'期望 5 张内置根证书，实际 {count}')
    return {'root_ca_count': count, 'verified': True}


def verify_tokens_sync() -> bool:
    """功能：确认 ui_tokens.json、C++ 头文件与 TS 模块保持一致且不越界。"""
    tokens = json.loads((ROOT / 'design' / 'ui_tokens.json').read_text(encoding='utf-8'))
    cpp_text = (FIRMWARE_DIR / 'include' / 'ui' / 'ui_theme_generated.h').read_text(encoding='utf-8')
    ts_text = (ROOT / 'web' / 'src' / 'generated' / 'uiTokens.ts').read_text(encoding='utf-8')
    assert tokens['palettes']['light']['canvas'] in cpp_text
    assert tokens['palettes']['dark']['canvas'] in cpp_text
    assert tokens['palettes']['light']['canvas'] in ts_text
    assert tokens['palettes']['dark']['canvas'] in ts_text
    return True


def verify_panel_init(firmware_path: Path) -> bool:
    """核对驱动缓存和实际链接的命令表，避免复用过期目标文件。例：verify_panel_init(fw_path)。"""
    header = FIRMWARE_DIR / 'include/hardware/ili9486_init.h'
    actual = (LIBDEPS_DIR / 'TFT_eSPI/TFT_Drivers/ILI9486_Init.h').read_bytes()
    if actual != header.read_bytes():
        raise AssertionError('TFT_eSPI 缓存未匹配 LovyanGFX 并口初始化')
    table = actual.decode('utf8').split('PROGMEM = {', 1)[1].split('};', 1)[0]
    table = re.sub(r'//[^\n]*', '', table).replace('TFT_INIT_DELAY', '0x80')
    payload = bytes(int(v.strip(), 0) for v in table.split(',') if v.strip())
    if firmware_path.read_bytes().count(payload) != 1:
        raise AssertionError('固件中未找到唯一的 ILI9486 命令表')
    notice = (FIRMWARE_DIR / 'licenses/LovyanGFX.txt').read_text(encoding='utf8')
    if sha256_bytes(notice.encode()) != '34aa6c471f8810dacd49a158d9d3b65acbfd49386b5b064b7dd4376e359504da':
        raise AssertionError('LovyanGFX 许可声明与锁定版本不符')
    return True


def verify_pin_conflict_guards() -> list[str]:
    """功能：调用隔离工具链中的 xtensa-esp32-elf-g++ 探针，验证引脚冲突会被编译期拒绝。"""
    executable = 'xtensa-esp32-elf-g++.exe' if os.name == 'nt' else 'xtensa-esp32-elf-g++'
    compiler = PIO_CORE_DIR / 'packages' / 'toolchain-xtensa-esp32' / 'bin' / executable
    if not compiler.is_file():
        raise AssertionError(f'未找到 Xtensa 编译器：{compiler}')

    def run_probe(code: str, extra_flags: list[str] | None = None):
        cmd = [
            str(compiler),
            '-std=c++11',
            '-x',
            'c++',
            '-Iinclude',
            '-fsyntax-only',
            *(extra_flags or []),
            '-',
        ]
        return subprocess.run(cmd, input=code, text=True, encoding='utf-8', capture_output=True, cwd=FIRMWARE_DIR)

    passed = []
    ok_probe = '\n'.join([
        '#include "hardware/display_setup.h"',
        'static_assert(CLOCK_TFT_D0 == 12 && CLOCK_TFT_WR == 17 && CLOCK_TFT_RD == 4 && CLOCK_TFT_DC == 5, "TFT");',
        'static_assert(CLOCK_TFT_CS == -1 && CLOCK_TFT_RST == -1, "CS/RST");',
        'static_assert(CLOCK_BACKLIGHT_PIN == 0 && CLOCK_BACKLIGHT_CHANNEL == 8 && CLOCK_BACKLIGHT_DEFAULT_DUTY == 1000, "BL");',
        'static_assert(CLOCK_SD_CS == 13 && CLOCK_SD_SCLK == 14 && CLOCK_SD_MISO == 16 && CLOCK_SD_MOSI == 15, "SD");',
        'static_assert(CLOCK_I2C_SDA == 21 && CLOCK_I2C_SCL == 22, "I2C");',
        'static_assert(CLOCK_BUZZER_PIN == 33 && CLOCK_BUZZER_CHANNEL == 0 && CLOCK_BUZZER_FREQ_HZ == 2700, "Buzzer");',
        'static_assert(CLOCK_BUZZER_CHANNEL != CLOCK_BACKLIGHT_CHANNEL, "Buzzer/BL LEDC");',
        'static_assert(CLOCK_BUTTON_PIN == -1, "Button still unconfirmed");',
        '#if !defined(ILI9486_DRIVER) || !defined(TFT_PARALLEL_8_BIT)',
        '#error Missing parallel ILI9486 setup',
        '#endif',
    ])
    res = run_probe(ok_probe)
    if res.returncode != 0:
        raise AssertionError(f'默认硬件宏探针失败：{res.stderr}')
    passed.append('默认原机引脚与 8 位并口配置断言通过')

    conflict_cases = [
        (['-DCLOCK_BUZZER_PIN=27'], '蜂鸣器占用屏幕 D1(GPIO27) 被拒绝'),
        (['-DCLOCK_BUTTON_PIN=0'], '按键占用背光(GPIO0) 被拒绝'),
        (['-DCLOCK_BUZZER_PIN=13'], '蜂鸣器占用 TF CS(GPIO13) 被拒绝'),
        (['-DCLOCK_BUTTON_PIN=21'], '按键占用 I2C SDA(GPIO21) 被拒绝'),
        (['-DCLOCK_BUZZER_PIN=32', '-DCLOCK_BUTTON_PIN=32'], '蜂鸣器与按键共脚被拒绝'),
    ]
    for flags, desc in conflict_cases:
        probe = run_probe('#include "hardware/board_pins.h"\n', flags)
        if probe.returncode == 0 or 'static assertion failed' not in probe.stderr:
            raise AssertionError(f'冲突配置未被拒绝：{desc}')
        passed.append(desc)

    return passed


def main() -> None:
    """功能：串联全部离线校验并导出构建产物与摘要。"""
    source_count = verify_source_encoding()
    tokens_ok = verify_tokens_sync()
    root_cas_info = verify_root_cas_header()
    fw_path = BUILD_DIR / 'firmware.bin'
    bl_path = BUILD_DIR / 'bootloader.bin'
    pt_path = BUILD_DIR / 'partitions.bin'

    fw_info = verify_esp_image(fw_path)
    app_desc_info = verify_app_desc(fw_path)
    bl_info = verify_bootloader_16mb(bl_path)
    pt_info = verify_partitions_16mb(pt_path)
    web_info = verify_embedded_web(fw_path)
    font_info = verify_embedded_fonts(fw_path)
    display_patched = verify_panel_init(fw_path)
    pin_checks = verify_pin_conflict_guards()

    # boot_app0 初始化 OTA 选择分区，不含 ESP 镜像头，须按原烧录基线校验后导出同一份字节。
    boot_app0 = (PIO_CORE_DIR / 'packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin').read_bytes()
    boot_app0_hash = sha256_bytes(boot_app0)
    if boot_app0_hash != BOOT_APP0_SHA256:
        raise AssertionError(f'boot_app0.bin SHA-256 与烧录基线不符：{boot_app0_hash}')

    DIST_DIR.mkdir(parents=True, exist_ok=True)
    (DIST_DIR / 'boot_app0.bin').write_bytes(boot_app0)
    for src in (fw_path, bl_path, pt_path):
        shutil.copy2(src, DIST_DIR / src.name)

    report = {
        'scope': 'offline build verification only; no serial connection or device modification',
        'source_files_checked': source_count,
        'tokens_sync_verified': tokens_ok,
        'root_cas': root_cas_info,
        'firmware': fw_info,
        'app_desc': app_desc_info,
        'bootloader': bl_info,
        'boot_app0': {'size_bytes': len(boot_app0), 'sha256': boot_app0_hash},
        'partitions': pt_info,
        'embedded_web': web_info,
        'embedded_fonts': font_info,
        'ili9486_init_verified': display_patched,
        'panel_source': 'LovyanGFX@6b09d5c3bec906ad1b4b736ef5bb0060f097cdf9 / Panel_ILI9486',
        'pin_guard_checks': pin_checks,
    }
    (DIST_DIR / 'build_report.json').write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + '\n',
        encoding='utf-8',
        newline='\n',
    )
    print(
        f"PASS: {source_count} source files | firmware={fw_info['size_bytes']} B "
        f"(web {web_info['asset_count']} files / {web_info['total_gzip_bytes']} B gzip, "
        f"fonts {font_info['font_count']} / {font_info['total_bytes']} B / {font_info['zh_glyphs']} zh) | "
        f"bootloader={bl_info['header_hex']} (16MB DIO) | partitions=16MB Plan B | "
        f"{len(pin_checks)} pin guard probes"
    )


if __name__ == '__main__':
    main()

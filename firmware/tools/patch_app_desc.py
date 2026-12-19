"""功能：在 firmware.bin 生成后将业务版本号写入 esp_app_desc_t，并重算镜像 XOR 校验和与 SHA-256。

原因：Arduino 预编译 libapp_update.a 中的 esp_app_desc.c.obj 将版本硬编码为 'esp-idf: v4.4.7 ...'，
      且同对象文件还包含 esp_ota_get_app_elf_sha256 / esp_ota_init_app_elf_sha256。
      通过构建后原地修补偏移 0x20 的描述符既保留 SDK 符号完整，又让 OTA 回滚界面显示真实业务版本号。
用法：platformio.ini 中通过 post:tools/patch_app_desc.py 注册为 firmware.bin 的 PostAction。
"""
import hashlib
import re
import struct
from datetime import datetime
from pathlib import Path

Import('env')  # type: ignore[name-defined]

APP_DESC_OFFSET = 0x20
APP_DESC_MAGIC = 0xABCD5432
PROJECT_NAME = 'weather-clock-v2'


def _read_version_from_ini(project_dir: Path) -> str:
    ini_text = (project_dir / 'platformio.ini').read_text(encoding='utf-8')
    match = re.search(r'CLOCK_V2_VERSION=\\?"([^"\\]+)\\?"', ini_text)
    if not match:
        raise RuntimeError('未在 platformio.ini 中找到 CLOCK_V2_VERSION 定义')
    return match.group(1)


def _write_fixed_cstr(buf: bytearray, offset: int, capacity: int, text: str) -> None:
    encoded = text.encode('utf-8')
    if len(encoded) >= capacity:
        raise RuntimeError(f'esp_app_desc 字段超长（{len(encoded)} >= {capacity}）：{text}')
    buf[offset : offset + capacity] = b'\x00' * capacity
    buf[offset : offset + len(encoded)] = encoded


def _patch_image(bin_path: Path, version: str) -> None:
    data = bytearray(bin_path.read_bytes())
    if len(data) < APP_DESC_OFFSET + 256 or data[0] != 0xE9:
        raise RuntimeError(f'非法 ESP32 镜像头：{bin_path}')

    magic = struct.unpack_from('<I', data, APP_DESC_OFFSET)[0]
    if magic != APP_DESC_MAGIC:
        raise RuntimeError(f'偏移 0x20 处未找到 esp_app_desc 魔数 0xABCD5432（实际 {hex(magic)}）')

    now = datetime.now()
    _write_fixed_cstr(data, APP_DESC_OFFSET + 16, 32, version)
    _write_fixed_cstr(data, APP_DESC_OFFSET + 48, 32, PROJECT_NAME)
    _write_fixed_cstr(data, APP_DESC_OFFSET + 80, 16, now.strftime('%H:%M:%S'))
    _write_fixed_cstr(data, APP_DESC_OFFSET + 96, 16, now.strftime('%b %d %Y'))

    # 严格按 ESP32 镜像格式重算全部程序段的 XOR 校验和及可选尾部 SHA-256
    offset = 24
    checksum = 0xEF
    segment_count = data[1]
    for _ in range(segment_count):
        _, seg_len = struct.unpack_from('<II', data, offset)
        offset += 8
        if offset + seg_len > len(data):
            raise RuntimeError('镜像程序段越界，拒绝修补')
        for b in data[offset : offset + seg_len]:
            checksum ^= b
        offset += seg_len

    digest_offset = (offset + 16) // 16 * 16
    data[digest_offset - 1] = checksum
    if data[23]:
        digest = hashlib.sha256(data[:digest_offset]).digest()
        data[digest_offset : digest_offset + 32] = digest

    bin_path.write_bytes(data)
    print(f'App desc patched: version={version}, project={PROJECT_NAME}, xor=0x{checksum:02x}')


def _post_bin_action(source, target, env) -> None:
    project_dir = Path(env.subst('$PROJECT_DIR'))
    bin_path = Path(str(target[0]))
    version = _read_version_from_ini(project_dir)
    _patch_image(bin_path, version)


env.AddPostAction('$BUILD_DIR/${PROGNAME}.bin', _post_bin_action)  # type: ignore[name-defined]

"""天气时钟首次烧录。默认仅检查本地构建包，不枚举串口、不连接设备。

用法：python scripts/flash.py --dry-run；实写须使用项目虚拟环境，同时提供
--write、--port <本地串口> 和 --expected-mac <目标设备的六组冒号分隔 MAC>。
--reset-mode 默认 no-reset，要求设备已进入下载模式。只使用可信构建包，摘要不能证明发布者身份。
"""
import argparse
import hashlib
import io
import json
import os
import re
import sys
from datetime import datetime
from pathlib import Path

# 支持 python -I scripts/flash.py：只引入脚本同目录的工程校验器。
sys.path.insert(0, str(Path(__file__).resolve().parent))
import verify_build as checks

ROOT = Path(__file__).resolve().parents[1]
SIZE = 16 << 20
NVS = 0x9000, 0x5000
# 右边界不含末地址，按擦除扇区划分，禁止 bootloader 越过分区表或固件进入 app1。
SLOTS = {
    'bootloader': (0x1000, 0x8000), 'partitions': (0x8000, 0x9000),
    'boot_app0': (0xe000, 0x10000), 'firmware': (0x10000, 0x410000),
}


def images_from(folder: Path) -> dict[int, bytes]:
    """从 folder（例如 ROOT / 'dist'）校验四镜像；偏移由硬件布局决定，不能由报告指定。"""
    report = json.loads((folder / 'build_report.json').read_text(encoding='utf-8'))
    images = {}
    for name, (start, limit) in SLOTS.items():
        path = folder / f'{name}.bin'
        data = path.read_bytes()
        digest = checks.sha256_bytes(data)
        if not data or start + len(data) > limit or digest != report[name]['sha256']:
            raise ValueError(f'{name} 为空、越界或 SHA-256 不匹配')
        if name == 'boot_app0':
            if digest != checks.BOOT_APP0_SHA256:
                raise ValueError('OTA 初始化镜像不符合工程基线')
        elif name == 'partitions':
            checks.verify_partitions_16mb(path)
        else:
            checks.verify_esp_image(path)
            if name == 'bootloader':
                checks.verify_bootloader_16mb(path)
            else:
                checks.verify_app_desc(path)
        images[start] = data
    return images


def check_identity(esp, expected_mac: str) -> None:
    """在启动 RAM 下载程序前核对芯片和用户指定的 MAC，拒绝受保护的设备。"""
    if esp.CHIP_NAME != 'ESP32' or esp.secure_download_mode:
        raise ValueError('仅支持普通下载模式的经典 ESP32')
    if bytes(esp.read_mac()).hex(':') != expected_mac.lower():
        raise ValueError('设备 MAC 不匹配')
    if esp.get_secure_boot_enabled() or esp.get_flash_encryption_enabled():
        raise ValueError('不支持启用安全启动或 Flash 加密的设备')


def program(esp, images: dict[int, bytes], folder: Path, write) -> None:
    """esp 是已核验的下载会话，folder 为本次专属备份目录，write 接收会话和镜像。
    例：program(stub, images, folder, write_images)。测试替换写入器，全流程无需物理串口。
    """
    if (esp.flash_id() >> 16) & 0xff != 0x18:
        raise ValueError('未识别到 16 MiB Flash，拒绝写入')
    result = {'write_started': False, 'verified': False, 'written': False, 'nvs_preserved': False}

    def record():
        (folder / 'flash_result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')

    record()
    # 每次重新读取，避免复用其他时钟或配置变更前的备份。校验落盘内容后才能进入写入阶段。
    backup = folder / 'flash_16MB.bin'
    with backup.open('xb') as stream:
        stream.write(esp.read_flash(0, SIZE))
        stream.flush()
        os.fsync(stream.fileno())
    snapshot = backup.read_bytes()
    if len(snapshot) != SIZE or hashlib.md5(snapshot).hexdigest() != esp.flash_md5sum(0, SIZE):
        raise OSError('整片备份与设备不一致，未写入')
    nvs_before = esp.flash_md5sum(*NVS)
    if nvs_before != hashlib.md5(snapshot[NVS[0]:sum(NVS)]).hexdigest():
        raise OSError('备份后 NVS 已变化，未写入')
    result.update(backup_sha256=checks.sha256_bytes(snapshot), nvs_md5_before=nvs_before,
                  images={hex(a): checks.sha256_bytes(b) for a, b in images.items()}, write_started=True)
    record()
    try:
        write(esp, images)
        result['written'] = True
        matches = {hex(a): esp.flash_md5sum(a, len(b)) == hashlib.md5(b).hexdigest() for a, b in images.items()}
        result['verify'] = matches
        result['nvs_preserved'] = esp.flash_md5sum(*NVS) == nvs_before
        result['verified'] = result['nvs_preserved'] and all(matches.values())
    finally:
        # 串口中断后不可再读设备，否则二次异常会遮住原始写入错误。
        record()
    if not result['verified']:
        raise OSError('镜像或 NVS 写后校验失败，请勿启动设备')


def write_images(esp, images: dict[int, bytes]) -> None:
    """将预检通过的内存内容交给 esptool 4.8.1，避免校验后重新打开可能已被替换的文件。"""
    from esptool.cmds import write_flash
    pairs = []
    for addr, data in images.items():
        stream = io.BytesIO(data)
        stream.name = f'{addr:#x}.bin'
        pairs.append((addr, stream))
    write_flash(esp, argparse.Namespace(
        addr_filename=pairs, chip='esp32', flash_size='keep', flash_mode='keep', flash_freq='keep',
        compress=True, no_compress=False, no_stub=False, force=False, erase_all=False,
        encrypt=False, encrypt_files=None, verify=False, ignore_flash_encryption_efuse_setting=False,
    ))


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--dry-run', action='store_true', help='仅校验四个镜像（默认）')
    mode.add_argument('--write', action='store_true', help='授权备份后写入指定设备')
    parser.add_argument('--port', help='明确指定本地串口，不自动选择')
    parser.add_argument('--expected-mac', help='ESP32 基础 MAC，格式 xx:xx:xx:xx:xx:xx')
    parser.add_argument('--reset-mode', choices=['no-reset', 'default-reset'])
    args = parser.parse_args()
    if args.write:
        if not re.fullmatch(r'COM[1-9][0-9]*|/dev/[\w./-]+', args.port or '', re.I):
            parser.error('写入必须显式指定本地 --port')
        if not re.fullmatch(r'(?:[0-9a-f]{2}:){5}[0-9a-f]{2}', args.expected_mac or '', re.I):
            parser.error('写入必须提供 --expected-mac')
    elif any(v is not None for v in (args.port, args.expected_mac, args.reset_mode)):
        parser.error('仅 --write 可使用串口参数；离线检查请省略它们')

    images = images_from(ROOT / 'dist')
    for name, (address, _) in SLOTS.items():
        print(f'{name}.bin @ {address:#08x}  {len(images[address])} B')
    if not args.write:
        print('PASS: 四镜像预检通过，未访问串口')
        return

    import esptool
    if esptool.__version__ != '4.8.1':
        raise RuntimeError('请使用项目 .venv 中的 esptool 4.8.1')
    folder = ROOT / 'backups' / datetime.now().strftime('preflash-%Y%m%d-%H%M%S-%f')
    folder.mkdir(parents=True, mode=0o700)
    print(f'本次备份及记录：{folder}', flush=True)
    esp = esptool.detect_chip(port=args.port, baud=115200, connect_mode=(args.reset_mode or 'no-reset').replace('-', '_'), connect_attempts=3)
    try:
        check_identity(esp, args.expected_mac)
        stub = esp.run_stub()
        stub.flash_set_parameters(SIZE)
        stub.change_baud(230400)
        program(stub, images, folder, write_images)
        print('写入及 NVS 核验通过，可手动复位')
    finally:
        esp._port.close()


if __name__ == '__main__':
    try:
        main()
    except Exception as exc:
        print(f'操作停止：{exc}', file=sys.stderr)
        sys.exit(1)

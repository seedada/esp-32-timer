"""验证烧录保护，不打开串口。参数：无；构建后执行 python -B tests/test_flash.py。
模拟设备只实现实际读写所需的接口，避免用真实串口测试误写和备份失败。
"""
import hashlib
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / 'scripts' / 'flash.py'
# 02 前缀表示本地管理的单播地址；两个样本只用于 MemoryChip 的身份匹配与拒绝测试。
MAC = '02:00:00:00:00:01'
OTHER_MOCK_MAC = '02:00:00:00:00:02'
sys.path.insert(0, str(SCRIPT.parent))


class MemoryChip:
    """用内存模拟 16 MiB Flash；测试通过修改属性模拟设备不匹配和读取故障。"""
    CHIP_NAME = 'ESP32'
    secure_download_mode = False

    def __init__(self):
        self.data = bytearray(b'\xff') * (16 << 20)
        self.data[0x9000:0x9004] = b'keep'

    def read_mac(self):
        return bytes.fromhex(MAC.replace(':', ''))

    def get_secure_boot_enabled(self):
        return False

    def get_flash_encryption_enabled(self):
        return False

    def flash_id(self):
        return 0x1840ef

    def read_flash(self, start, size):
        return bytes(self.data[start:start + size])

    def flash_md5sum(self, start, size):
        return hashlib.md5(self.data[start:start + size]).hexdigest()


class FlashChecks(unittest.TestCase):
    def test_cli_offline(self):
        self.assertTrue(SCRIPT.exists(), '缺少独立烧录入口')
        for args, expected in [([], 0), (['--dry-run'], 0), (['--write'], 2),
                               (['--write', '--port', 'fake'], 2), (['--port', 'fake'], 2),
                               (['--write', '--expected-mac', MAC], 2)]:
            result = subprocess.run([sys.executable, '-I', '-S', '-B', '-X', 'utf8', str(SCRIPT), *args],
                                    cwd=ROOT / 'web', capture_output=True)
            self.assertEqual(result.returncode, expected, result.stderr.decode('utf-8'))

    def test_corrupt_package(self):
        import flash
        with tempfile.TemporaryDirectory(dir=ROOT / 'backups') as tmp:
            folder = Path(tmp)
            for name in ['build_report.json', 'bootloader.bin', 'partitions.bin', 'boot_app0.bin', 'firmware.bin']:
                (folder / name).write_bytes((ROOT / 'dist' / name).read_bytes())
            (folder / 'firmware.bin').write_bytes(b'bad')
            with self.assertRaises(ValueError):
                flash.images_from(folder)
            (folder / 'boot_app0.bin').unlink()
            with self.assertRaises(FileNotFoundError):
                flash.images_from(folder)

    def test_device_guards(self):
        import flash
        chip = MemoryChip()
        flash.check_identity(chip, MAC)
        with self.assertRaises(ValueError):
            flash.check_identity(chip, OTHER_MOCK_MAC)
        for field, bad in [('CHIP_NAME', 'ESP32-S3'), ('secure_download_mode', True),
                           ('get_secure_boot_enabled', lambda: True), ('get_flash_encryption_enabled', lambda: True)]:
            with patch.object(chip, field, bad), self.assertRaises(ValueError):
                flash.check_identity(chip, MAC)

    def test_esptool_adapter(self):
        """只模拟串口下载器，让真实 esptool 执行镜像解析与分块，检查写入地址和内容。"""
        import contextlib
        import io
        import zlib
        from unittest.mock import MagicMock
        import flash
        images = flash.images_from(ROOT / 'dist')
        chip = MagicMock(CHIP_NAME='ESP32', secure_download_mode=False, IMAGE_CHIP_ID=0,
                         IS_STUB=True, FLASH_WRITE_SIZE=16384, FLASH_SECTOR_SIZE=4096, WRITE_FLASH_ATTEMPTS=1)
        chip.get_secure_boot_enabled.return_value = False
        chip.get_flash_encryption_enabled.return_value = False
        chip.get_chip_revision.return_value = 301
        chip.get_major_chip_version.return_value = 3
        chip.get_minor_chip_version.return_value = 1
        chip.flash_id.return_value = 0x1840ef
        sent = {}

        def begin(size, compressed, addr):
            sent[addr] = bytearray()
            return (compressed + 16383) // 16384

        chip.flash_defl_begin.side_effect = begin
        chip.flash_defl_block.side_effect = lambda block, seq, timeout: sent[next(reversed(sent))].extend(block)
        chip.flash_md5sum.side_effect = lambda addr, size: hashlib.md5(zlib.decompress(sent[addr])).hexdigest()
        with contextlib.redirect_stdout(io.StringIO()):
            flash.write_images(chip, images)
        self.assertEqual({k: zlib.decompress(v) for k, v in sent.items()}, images)
        chip.erase_flash.assert_not_called()

    def test_backup_and_write(self):
        import flash
        images = flash.images_from(ROOT / 'dist')
        self.assertEqual(list(images), [0x1000, 0x8000, 0xe000, 0x10000])
        for fault in ('capacity', 'backup', 'nvs', 'image', None):
            chip = MemoryChip()
            writes = []
            if fault == 'capacity':
                chip.flash_id = lambda: 0x1640ef
            if fault == 'backup':
                chip.read_flash = lambda start, size: bytes(size)
            with tempfile.TemporaryDirectory(dir=ROOT / 'backups') as tmp:
                folder = Path(tmp)

                def write(esp, blocks):
                    self.assertEqual((folder / 'flash_16MB.bin').read_bytes(), esp.data)
                    writes.append(True)
                    for addr, payload in blocks.items():
                        esp.data[addr:addr + len(payload)] = payload
                    if fault in ('nvs', 'image'):
                        esp.data[0x9000 if fault == 'nvs' else 0x10000] ^= 1

                if fault:
                    with self.assertRaises((ValueError, OSError)):
                        flash.program(chip, images, folder, write)
                else:
                    flash.program(chip, images, folder, write)
                    self.assertTrue(json.loads((folder / 'flash_result.json').read_text(encoding='utf-8'))['verified'])
                    self.assertEqual(chip.data[0x9000:0x9004], b'keep')
                self.assertEqual(bool(writes), fault not in ('capacity', 'backup'))


if __name__ == '__main__':
    (ROOT / 'backups').mkdir(exist_ok=True)
    unittest.main()

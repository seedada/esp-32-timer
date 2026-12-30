"""离线验证区间协议；无参数，例：python -X utf8 tests/test_history_range.py。"""
import binascii
import struct
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def test_history_range() -> None:
    """以标准库独立生成负温、零湿度和缺测样本，避免解码器与测试共用错误的 CRC。"""
    data = struct.pack('<I5h', 1704067200, -13, 0, -32768, 650, 10085)
    record = data + struct.pack('<H', binascii.crc_hqx(data, 65535))
    subprocess.run(['node', 'tests/history_range.cjs', record.hex()], cwd=ROOT, check=True, timeout=30)


if __name__ == '__main__':
    test_history_range()

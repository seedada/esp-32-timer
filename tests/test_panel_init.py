"""离线核对 ILI9486 上电命令及随附许可，无参数。例：python -B tests/test_panel_init.py。"""
from pathlib import Path
import hashlib
import json

ROOT = Path(__file__).resolve().parents[1]
FW = ROOT / 'firmware'
# 按 LovyanGFX 6b09d5c 的 Panel_ILI9486 复核；TFT_eSPI 用命令条数代替结束符，
# 0x80 表示参数后跟毫秒数。并口须在开屏前切换为每像素两字节。
EXPECTED = bytes.fromhex('''
    0e c0 02 17 15 c1 01 41 c5 03 00 12 80 b1 01 a0 b4 01 02
    b6 03 02 02 3b b7 01 c6 f7 04 a9 51 2c 82
    e0 0f 0f 1f 1c 0c 0f 08 48 98 37 0a 13 04 11 0d 00
    e1 0f 0f 32 2e 0b 0d 05 47 75 37 06 10 03 24 20 00
    11 80 78 38 00 3a 01 55 29 80 64
''')


def test_panel_init():
    """用构建产物检查真实链接结果，避免仅修改缓存而仍交付旧固件。"""
    image = (ROOT / 'dist/firmware.bin').read_bytes()
    # 旧表在本板横屏下出现上下镜像，不能通过改旋转编号掩盖扫描方向问题。
    pins = (FW / 'include/hardware/board_pins.h').read_text(encoding='utf8')
    assert '#define CLOCK_SCREEN_ROTATION 3' in pins.splitlines()
    mirrored = EXPECTED.replace(bytes.fromhex('b6 03 02 02 3b'), bytes.fromhex('b6 03 02 22 3b'))
    assert mirrored not in image, '固件仍含上下镜像版 B6 02 22 3B'
    assert image.count(EXPECTED) == 1, '固件未唯一嵌入开源 ILI9486 命令表'
    header = FW / 'include/hardware/ili9486_init.h'
    cache = FW / '.pio/libdeps/esp32dev_16mb/TFT_eSPI/TFT_Drivers/ILI9486_Init.h'
    assert header.read_bytes() == cache.read_bytes()
    assert not (header.parent / 'factory_tft_init.h').exists()
    license_text = (FW / 'licenses/LovyanGFX.txt').read_text(encoding='utf8')
    assert hashlib.sha256(license_text.encode()).hexdigest() == '34aa6c471f8810dacd49a158d9d3b65acbfd49386b5b064b7dd4376e359504da'
    report = json.loads((ROOT / 'dist/build_report.json').read_text(encoding='utf8'))
    assert report['ili9486_init_verified'] is True
    print('PASS: LovyanGFX ILI9486 / RGB565 / 14 条命令 / 许可原文')


if __name__ == '__main__':
    test_panel_init()

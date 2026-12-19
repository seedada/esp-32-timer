"""从实际渲染参数和 VLW 字形核对刷新边界，不依赖 Pillow。
参数：无。例：python -X utf8 tests/display_regression.py，也由 UI 测试入口调用。
"""
from pathlib import Path
import re
import struct
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import verify_build

FW = ROOT / 'firmware'
CPP = (FW / 'src/ui/clock_renderer.cpp').read_text(encoding='utf8')


def forecast_geometry():
    """读取生产代码的卡片相对坐标，避免测试只验证自身常量；例：day, icon, size, temp = forecast_geometry()。"""
    code = CPP.split('void ClockRenderer::renderForecastCard(')[1]
    day, icon, temp = re.findall(r'cx, r\.y \+ (\d+)', code)
    size = re.search(r'cx, r\.y \+ \d+, (\d+), pal, pal.card', code)[1]
    return int(day), int(icon), int(size), int(temp)


class DisplayRegression(unittest.TestCase):
    def test_minute_clear(self):
        # 04:44:11 定位后局刷到 59，非零像素延伸至 x=265，切换分钟或隐藏秒数都要擦净。
        code = CPP.split('void ClockRenderer::renderClockCard(')[1].split('char timeBuf')[0]
        left, top, dw, dh = map(int, re.search(
            r'fillRect\(r.x \+ (\d+), r.y \+ (\d+), r.w - (\d+), r.h - (\d+)', code).groups())
        self.assertTrue(left <= 264 and left + 276 - dw >= 266 and top <= 79 and top + 196 - dh >= 102,
                        '换分钟未覆盖旧秒数右缘')

    def test_forecast_margin(self):
        day, icon, size, temp = forecast_geometry()
        data = (FW / 'generated_fonts/ui_zh.vlw').read_bytes()
        count, _, _, _, asc, desc = struct.unpack_from('>6i', data)
        rows = list(struct.iter_unpack('>7i', data[24:24 + count * 28]))
        desc = max([desc] + [h - dy for c, h, _, _, dy, _, _ in rows if 32 < c < 127 or c > 255])
        base = asc - (asc + desc) // 2
        bounds = {chr(c): (base - dy, base - dy + h) for c, h, _, _, dy, _, _ in rows}
        chars = '-0123456789/°'
        self.assertGreaterEqual(62 - temp - max(bounds[c][1] for c in chars), 2)
        self.assertLess(day + max(bounds[c][1] for c in '今天明后'), icon - size // 2)
        self.assertLess(icon + size // 2 + 1, temp + min(bounds[c][0] for c in chars))

    def test_missing_after_url(self):
        # 仅在内存中增加一个缺字，真实字库和固件仍由构建脚本逐字节核验。
        read = Path.read_text
        def fixture(path, *args, **kwargs):
            text = read(path, *args, **kwargs)
            if path.name == 'clock_renderer.cpp':
                return text.replace('自动关闭', '自动关闭龘') + '\n// "麤"\n/* "鑫" */'
            return text
        with patch.object(Path, 'read_text', fixture):
            with self.assertRaisesRegex(AssertionError, '使用的字符：龘$'):
                verify_build.verify_embedded_fonts(ROOT / 'dist/firmware.bin')


if __name__ == '__main__':
    unittest.main()

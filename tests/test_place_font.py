"""检查地名实际位图，避免只有索引而真机仍显示空白。用法：python -X utf8 tests/test_place_font.py。"""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'firmware/tools'))
from generate_ui_fonts import parse_and_validate_vlw


def check_places():
    """无参数；直接比对普通构建产物，避免只验证源字库而漏掉旧固件。"""
    directory = ROOT / 'firmware/generated_fonts'
    raw = (directory / 'ui_zh.vlw').read_bytes()
    _, records, _ = parse_and_validate_vlw(raw, 'ui_zh')
    glyphs = {chr(r[0]): data for r, data in records if any(data)}
    sample = '柳州市鱼峰区'
    missing = set(sample) - glyphs.keys()
    assert not missing, f'样例缺字：{missing}'
    assert len({glyphs[c] for c in sample}) == len(sample), '样例包含重复占位图'
    names = set((directory / 'place_chars.txt').read_text(encoding='utf-8').splitlines()[0])
    assert len(names) > 1000 and names <= glyphs.keys(), names - glyphs.keys()
    assert raw in (ROOT / 'dist/firmware.bin').read_bytes(), '固件未嵌入当前地名字库'
    print(f'{sample}：六字位图完整，地名字形 {len(names)} 个')


if __name__ == '__main__':
    check_places()

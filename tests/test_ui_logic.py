"""功能：校验定时浅/深色切换、跨午夜区间、未校时兜底、亮度安全钳制与布局像素守恒。

参数：无，使用固定时间样例，避免依赖系统时钟。
用法：python -X utf8 tests/test_ui_logic.py
"""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def resolve_theme(mode: str, light_min: int, dark_min: int, fallback: str, synced: bool, now_min: int, preview_active=False, preview_theme='dark') -> str:
    if preview_active:
        return preview_theme
    if mode in ('light', 'dark'):
        return mode
    if not synced or light_min == dark_min:
        return fallback
    now = max(0, min(1439, now_min))
    if light_min < dark_min:
        return 'light' if light_min <= now < dark_min else 'dark'
    return 'light' if (now >= light_min or now < dark_min) else 'dark'


def resolve_brightness(auto_bl: bool, day_bl: int, night_bl: int, theme: str, min_bl=40, max_bl=1023) -> int:
    def clamp(v: int) -> int:
        return max(min_bl, min(max_bl, v))

    if not auto_bl:
        return clamp(day_bl)
    return clamp(day_bl if theme == 'light' else night_bl)


def test_schedule_rules() -> None:
    # 常规白天区间 07:00–19:00
    assert resolve_theme('auto', 420, 1140, 'dark', True, 419) == 'dark'
    assert resolve_theme('auto', 420, 1140, 'dark', True, 420) == 'light'
    assert resolve_theme('auto', 420, 1140, 'dark', True, 1139) == 'light'
    assert resolve_theme('auto', 420, 1140, 'dark', True, 1140) == 'dark'
    # 跨午夜区间 22:00–06:00 为浅色
    assert resolve_theme('auto', 1320, 360, 'dark', True, 1319) == 'dark'
    assert resolve_theme('auto', 1320, 360, 'dark', True, 1320) == 'light'
    assert resolve_theme('auto', 1320, 360, 'dark', True, 0) == 'light'
    assert resolve_theme('auto', 1320, 360, 'dark', True, 359) == 'light'
    assert resolve_theme('auto', 1320, 360, 'dark', True, 360) == 'dark'
    # 未校时与起止相同兜底
    assert resolve_theme('auto', 420, 1140, 'dark', False, 600) == 'dark'
    assert resolve_theme('auto', 420, 1140, 'light', False, 1200) == 'light'
    assert resolve_theme('auto', 600, 600, 'light', True, 600) == 'light'
    # 固定模式与预览覆盖
    assert resolve_theme('light', 420, 1140, 'dark', True, 1300) == 'light'
    assert resolve_theme('dark', 420, 1140, 'light', True, 600) == 'dark'
    assert resolve_theme('dark', 420, 1140, 'dark', True, 600, preview_active=True, preview_theme='light') == 'light'
    # 亮度钳制
    assert resolve_brightness(True, 0, 10, 'light') == 40
    assert resolve_brightness(True, 1000, 260, 'dark') == 260
    assert resolve_brightness(False, 800, 200, 'dark') == 800
    assert resolve_brightness(True, 9999, 200, 'light') == 1023


def test_layout_geometry() -> None:
    tokens = json.loads((ROOT / 'design' / 'ui_tokens.json').read_text(encoding='utf-8'))
    canvas = tokens['canvas']
    rects = tokens['rects']
    w, h = canvas['width'], canvas['height']
    assert w == 480 and h == 320
    # 主视觉行水平无缝守恒
    assert rects['clockCard']['x'] + rects['clockCard']['w'] + canvas['gap'] == rects['weatherCard']['x']
    assert rects['weatherCard']['x'] + rects['weatherCard']['w'] + canvas['paddingX'] == w
    # 底部行水平守恒
    assert rects['indoorCard']['x'] + rects['indoorCard']['w'] + canvas['gap'] == rects['forecastCard']['x']
    assert rects['forecastCard']['x'] + rects['forecastCard']['w'] + canvas['paddingX'] == w
    # 纵向守恒与主次面积占比（主视觉应占 ~76%）
    assert rects['clockCard']['y'] + rects['clockCard']['h'] + canvas['gap'] == rects['indoorCard']['y']
    assert rects['indoorCard']['y'] + rects['indoorCard']['h'] + canvas['paddingBottom'] == h
    hero_area = (rects['clockCard']['w'] + rects['weatherCard']['w']) * rects['clockCard']['h']
    sub_area = (rects['indoorCard']['w'] + rects['forecastCard']['w']) * rects['indoorCard']['h']
    ratio = hero_area / (hero_area + sub_area)
    assert 0.72 <= ratio <= 0.80, f'主视觉占比异常：{ratio:.3f}'
    print(f'PASS: schedule rules & 480x320 geometry (hero={ratio * 100:.1f}%, secondary={(1 - ratio) * 100:.1f}%)')


def period_label(hour: int) -> str:
    h = hour % 24
    if h < 5:
        return '凌晨'
    if h < 11:
        return '上午'
    if h < 13:
        return '中午'
    if h < 18:
        return '下午'
    return '晚上'


def test_period_labels() -> None:
    expected = {
        0: '凌晨', 4: '凌晨',
        5: '上午', 10: '上午',
        11: '中午', 12: '中午',
        13: '下午', 14: '下午', 17: '下午',
        18: '晚上', 23: '晚上',
    }
    for h, label in expected.items():
        assert period_label(h) == label, f'小时 {h} 时段错误'


if __name__ == '__main__':
    test_schedule_rules()
    test_period_labels()
    test_layout_geometry()

    # 让既有 UI 入口同时检查编译产物，避免只测主题尺寸而漏掉局刷边界。
    import unittest
    from display_regression import DisplayRegression
    unittest.main()

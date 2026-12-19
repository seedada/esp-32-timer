"""功能：将 design/ui_tokens.json 同步生成固件 RGB565 头文件与前端 RGB888 TypeScript 模块。

参数：无；默认读取 design/ui_tokens.json。
用法：python -X utf8 firmware/tools/generate_ui_tokens.py
原因：双端共享同一份坐标与配色源，避免真机屏幕和网页预览在演进中产生偏移或色差。
"""
import json
from pathlib import Path

COLOR_KEYS = [
    'canvas',
    'card',
    'cardMuted',
    'textPrimary',
    'textSecondary',
    'accent',
    'warm',
    'cloud',
    'cloudShadow',
    'rain',
    'snow',
    'ok',
    'warn',
]
RECT_KEYS = ['topBar', 'clockCard', 'weatherCard', 'indoorCard', 'forecastCard']


def hex_to_rgb565(hex_color: str) -> str:
    """功能：将 #RRGGBB 转换为 ILI9486 使用的 16 位 RGB565 十六进制字面量。"""
    value = hex_color.lstrip('#')
    if len(value) != 6:
        raise ValueError(f'非法颜色格式：{hex_color}')
    r = int(value[0:2], 16)
    g = int(value[2:4], 16)
    b = int(value[4:6], 16)
    rgb565 = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
    return f'0x{rgb565:04X}'


def write_if_changed(path: Path, content: str) -> None:
    """功能：内容发生变化时才写盘，保留增量编译时间戳。"""
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text(encoding='utf-8') != content:
        path.write_text(content, encoding='utf-8', newline='\n')


def build_cpp_header(tokens: dict) -> str:
    canvas = tokens['canvas']
    rects = tokens['rects']
    palettes = tokens['palettes']
    defaults = tokens['defaults']

    rect_decls = []
    for key in RECT_KEYS:
        r = rects[key]
        const_name = 'k' + key[0].upper() + key[1:] + 'Rect'
        rect_decls.append(f"constexpr UiRect {const_name}{{{r['x']}, {r['y']}, {r['w']}, {r['h']}, {r['r']}}};")

    def palette_initializer(name: str) -> str:
        pal = palettes[name]
        items = [f'  {hex_to_rgb565(pal[k])},  // {k}: {pal[k]}' for k in COLOR_KEYS]
        return '\n'.join(items)

    lines = [
        '// 由 firmware/tools/generate_ui_tokens.py 自动生成，请勿手工修改。',
        '#pragma once',
        '#include <stdint.h>',
        '',
        'namespace ui {',
        '',
        '/** 功能：描述屏幕上的圆角矩形区域（单位：逻辑像素）。 */',
        'struct UiRect {',
        '  int16_t x;',
        '  int16_t y;',
        '  int16_t w;',
        '  int16_t h;',
        '  int16_t r;',
        '};',
        '',
        '/** 功能：浅色/深色共用的 RGB565 配色表，由 design/ui_tokens.json 转换而来。 */',
        'struct ThemePalette {',
    ]
    for key in COLOR_KEYS:
        lines.append(f'  uint16_t {key};')
    lines.extend([
        '};',
        '',
        f"constexpr int16_t kScreenWidth = {canvas['width']};",
        f"constexpr int16_t kScreenHeight = {canvas['height']};",
        f"constexpr int16_t kLayoutPaddingX = {canvas['paddingX']};",
        f"constexpr int16_t kLayoutPaddingBottom = {canvas['paddingBottom']};",
        f"constexpr int16_t kLayoutGap = {canvas['gap']};",
        '',
        *rect_decls,
        '',
        'constexpr ThemePalette kLightPalette = {',
        palette_initializer('light'),
        '};',
        '',
        'constexpr ThemePalette kDarkPalette = {',
        palette_initializer('dark'),
        '};',
        '',
        f"constexpr uint16_t kDefaultLightStartMinutes = {defaults['lightStartMinutes']};",
        f"constexpr uint16_t kDefaultDarkStartMinutes = {defaults['darkStartMinutes']};",
        f"constexpr bool kDefaultFallbackIsDark = {'true' if defaults['fallbackTheme'] == 'dark' else 'false'};",
        f"constexpr bool kDefaultAutoBrightness = {'true' if defaults['autoBrightness'] else 'false'};",
        f"constexpr uint16_t kDefaultDayBrightness = {defaults['dayBrightness']};",
        f"constexpr uint16_t kDefaultNightBrightness = {defaults['nightBrightness']};",
        f"constexpr uint16_t kMinSafeBrightness = {defaults['minBrightness']};",
        f"constexpr uint16_t kMaxSafeBrightness = {defaults['maxBrightness']};",
        f"constexpr bool kDefaultShowSeconds = {'true' if defaults['showSeconds'] else 'false'};",
        f"constexpr bool kDefaultUse24Hour = {'true' if defaults['use24Hour'] else 'false'};",
        '',
        '}  // namespace ui',
        '',
    ])
    return '\n'.join(lines)


def build_ts_module(tokens: dict) -> str:
    palette_fields = '\n'.join(f'  {k}: string;' for k in COLOR_KEYS)
    rect_json = json.dumps(tokens['rects'], ensure_ascii=False, indent=2)
    palette_json = json.dumps(tokens['palettes'], ensure_ascii=False, indent=2)
    canvas_json = json.dumps(tokens['canvas'], ensure_ascii=False, indent=2)
    defaults_json = json.dumps(tokens['defaults'], ensure_ascii=False, indent=2)

    return '\n'.join([
        '// 由 firmware/tools/generate_ui_tokens.py 自动生成，请勿手工修改。',
        "export type ThemeKind = 'light' | 'dark';",
        "export type AppearanceMode = 'auto' | 'light' | 'dark';",
        '',
        'export interface UiRect {',
        '  x: number;',
        '  y: number;',
        '  w: number;',
        '  h: number;',
        '  r: number;',
        '}',
        '',
        'export interface UiPalette {',
        palette_fields,
        '}',
        '',
        f'export const UI_CANVAS = {canvas_json} as const;',
        '',
        f'export const UI_RECTS: Record<string, UiRect> = {rect_json};',
        '',
        f'export const UI_PALETTES: Record<ThemeKind, UiPalette> = {palette_json};',
        '',
        f'export const UI_DEFAULTS = {defaults_json} as const;',
        '',
    ])


def generate_ui_tokens(project_root: Path | None = None) -> dict:
    """功能：读取令牌 JSON 并写出 C++ 与 TS 双端文件，返回校验元数据。"""
    root = project_root or Path(__file__).resolve().parents[2]
    tokens_path = root / 'design' / 'ui_tokens.json'
    tokens = json.loads(tokens_path.read_text(encoding='utf-8'))

    cpp_path = root / 'firmware' / 'include' / 'ui' / 'ui_theme_generated.h'
    ts_path = root / 'web' / 'src' / 'generated' / 'uiTokens.ts'

    cpp_text = build_cpp_header(tokens)
    ts_text = build_ts_module(tokens)
    write_if_changed(cpp_path, cpp_text)
    write_if_changed(ts_path, ts_text)
    print(f'Generated UI tokens -> {cpp_path.name}, {ts_path.name}')
    return {'cpp': str(cpp_path), 'ts': str(ts_path), 'tokens': tokens}


if __name__ == '__main__':
    generate_ui_tokens()

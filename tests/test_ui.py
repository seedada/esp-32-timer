"""检查天气差异绘制，避免只改风力却清空整张卡片。

参数：无；用法：python -X utf8 tests/test_ui.py。只检查渲染源码，不访问屏幕。
"""
import re
from pathlib import Path

SOURCE = (Path(__file__).resolve().parents[1] / 'firmware/src/ui/clock_renderer.cpp').read_text(encoding='utf-8')


def test_weather_repaint() -> None:
    for card in ('Weather', 'Forecast'):
        method = f'render{card}Card'
        body = SOURCE.split(f'void ClockRenderer::{method}(', 1)[1].split('\n}', 1)[0]
        assert re.search(r'if \(fullCard\) \{\s*tft\.fillSmoothRoundRect', body), f'{card} 的圆角背景只应在全绘时写入'
        assert body.count('fillSmoothRoundRect') == 1
        assert f'{method}(vm, pal, false)' in SOURCE
        assert f'{method}(vm, pal, true)' in SOURCE

    # 温度、描述、副标题必须独立比较；空副标题也要能清除旧风力文字。
    assert 'vm.weatherValid && vm.outdoorTempC != lastVm_.outdoorTempC' in SOURCE
    assert 'strcmp(vm.weatherText, lastVm_.weatherText)' in SOURCE
    assert 'strcmp(vm.weatherSubText, lastVm_.weatherSubText)' in SOURCE
    assert SOURCE.index('tft.fillRect', SOURCE.index('void ClockRenderer::renderWeatherLine')) < SOURCE.index('if (text[0])')
    assert 'tft.setViewport(' in SOURCE and 'tft.resetViewport()' in SOURCE


def test_hidden_readings() -> None:
    # 无效日期的隐藏数据和缺失气压不能触发反复重画，尤其 NaN 与自身不相等。
    assert 'if (!a.valid && !b.valid) return true;' in SOURCE
    assert re.search(r'forecastEqual\(item, lastVm_\.forecast\[i\]\)\) continue;', SOURCE)
    assert 'vm.hasIndoorPressure &&' in SOURCE
    assert 'if (!vm.sensorValid) return false;' in SOURCE


if __name__ == '__main__':
    test_weather_repaint()
    test_hidden_readings()
    print('PASS: 天气卡局部绘制与隐藏读数源码检查')

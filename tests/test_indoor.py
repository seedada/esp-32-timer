"""检查温度跨档、零湿度和缺测。无参数，示例：python -X utf8 tests/test_indoor.py。"""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_indoor():
    assert 'equalWithTolerance' not in (ROOT / 'firmware/src/ui/clock_renderer.cpp').read_text(encoding='utf-8'), '10.14 → 10.16 必须重绘'
    # 使用实际预览函数，确保无气压的 AHT20 不会借用示例气压。
    subprocess.run(['node', '--experimental-strip-types', '--input-type=module', '-e', '''
import assert from 'node:assert/strict';
import * as ui from './src/utils/indoor.ts';
const sensor = {detected:true, model:'AHT20', temperatureC:10.1, humidityPct:0, pressureKpa:null};
const data = ui.indoorSnapshot(sensor, true);
assert.equal(data.indoorHumidityPct, 0);
assert.equal(data.indoorPressureKpa, null);
assert.equal(ui.indoorSnapshot(sensor, false).indoorHumidityPct, null);
assert.equal(ui.indoorSnapshot({...sensor, humidityPct:null}, true).indoorHumidityPct, null);
assert.equal(ui.indoorSnapshot({...sensor, temperatureC:null}, true).indoorHumidityPct, 0);
assert.equal(ui.indoorSnapshot({...sensor, humidityPct:101}, true).indoorHumidityPct, null);
'''], cwd=ROOT / 'web', check=True)
    renderer = (ROOT / 'firmware/src/ui/clock_renderer.cpp').read_text(encoding='utf-8')
    assert 'vm.hasIndoorHumidity != previous.hasIndoorHumidity' in renderer, '湿度从缺测到 0% 也要重绘'
    assert 'vm.indoorTempC != previous.indoorTempC' in renderer
    assert 'vm.indoorHumidityPct != previous.indoorHumidityPct' in renderer
    for file in ['web_server.cpp', 'ui/ui_manager.cpp']:
        assert '.displayTemperature()' in (ROOT / 'firmware/src' / file).read_text(encoding='utf-8')
    print('PASS: 室内读数与显示精度')


if __name__ == '__main__':
    test_indoor()

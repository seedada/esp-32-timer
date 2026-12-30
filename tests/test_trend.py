"""用 Node 运行真实趋势算法，检查长时段降采样不污染统计。用法：python tests/test_trend.py。"""
import subprocess
from pathlib import Path


def test_trend():
    # 两个时间桶的样本数量不同，若对桶均值再次求均值就会得到错误结果。
    subprocess.run(['node', '--experimental-strip-types', '--input-type=module', '-e', '''
import { trend } from './src/utils/trend.ts';
import assert from 'node:assert/strict';
const samples = [0, 10, null, 50].map((indoorHum,i)=>({time:Date.UTC(2025,11,31,16+(i===3?2:0),i*10), indoorHum}));
const s = trend(samples,'indoorHum',3600000);
assert.deepEqual([s.min,s.max,s.avg],[0,50,20]);
assert.deepEqual(s.points.map(p=>p[1]),[5,50]);
assert.equal(trend(samples,'outdoorC',0).points.length,0);
assert.deepEqual(trend(samples,'indoorHum',0).points.map(p=>p[1]),[0,10,null,50]);
'''], cwd=Path(__file__).resolve().parents[1] / 'web', check=True)


if __name__ == '__main__':
    test_trend()

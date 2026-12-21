"""用本地 TypeScript 编译器检查概览读数。用法：python tests/test_overview.py，无参数。"""
import subprocess
from pathlib import Path

# 缺测不能被转换为 0%；断网后即使还有旧 RSSI 也不应继续画线。
if __name__ == '__main__':
    subprocess.run(['node', '-e', '''
const assert = require('node:assert/strict');
const ts = require('typescript');
const fs = require('fs');
const file = 'src/utils/monitor.ts';
assert.ok(fs.existsSync(file), '缺少监控读数转换');
const api = {};
new Function('exports', ts.transpile(fs.readFileSync(file,'utf8'), {module:ts.ModuleKind.CommonJS}))(api);
const sample = {cpuLoadPct:0,heapBytes:400,freeHeapBytes:100,wifiConnected:true,wifiRssi:-54};
assert.deepEqual(api.readings(sample),[0,75,-54]);
assert.deepEqual(api.readings({...sample,wifiConnected:false,heapBytes:0,cpuLoadPct:null}),[null,null,null]);
assert.deepEqual(api.readings({freeHeapBytes:120}),[null,null,null]);
assert.deepEqual(api.readings({...sample,freeHeapBytes:401,cpuLoadPct:101,wifiRssi:0}),[null,null,null]);
'''], cwd=Path(__file__).resolve().parents[1] / 'web', check=True)

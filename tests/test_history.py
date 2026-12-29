"""功能：离线验证 history_logic.h 契约、TF 门禁约束与前端 csvParser.ts 智能识别逻辑。

参数：可设 PLATFORMIO_CORE_DIR 指向已有工具链，默认使用项目 .pio-core。
用法：python -I -B -X utf8 tests/test_history.py
"""
import os
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE_DIR = ROOT / 'firmware'
PIO_CORE_DIR = Path(os.environ.get('PLATFORMIO_CORE_DIR', str(ROOT / '.pio-core')))


def test_history_logic_cpp_syntax() -> None:
    """用隔离工具链编译器检查 history_logic.h 的 C++11 语法与 static_assert 约束。"""
    name = 'xtensa-esp32-elf-g++.exe' if os.name == 'nt' else 'xtensa-esp32-elf-g++'
    compiler = PIO_CORE_DIR.resolve() / 'packages' / 'toolchain-xtensa-esp32' / 'bin' / name
    assert compiler.is_file(), f'未找到 Xtensa 编译器：{compiler}'
    probe = '\n'.join([
        '#include "storage/history_logic.h"',
        'static_assert(sizeof(storage::HistorySample) == 24, "sample size");',
        'static_assert(storage::kHistoryChunkBytes == 32768UL, "32KiB chunk");',
        'static_assert(storage::isHistoryChunkPath("clock_v2/day_20261222.csv"), "daily");',
        'static_assert(storage::isHistoryChunkPath("clock_v2/log_202612.csv"), "monthly");',
        'static_assert(storage::isHistoryChunkPath("t.csv") && storage::isHistoryChunkPath("w.csv") && storage::isHistoryChunkPath("2025v.csv"), "legacy");',
        'static_assert(!storage::isHistoryChunkPath("../t.csv") && !storage::isHistoryChunkPath("other.csv"), "restricted");',
        'static_assert(!storage::isHistoryChunkPath("clock_v2/day_2026122x.csv") && !storage::isHistoryChunkPath("clock_v2/log_202612.csv.bak"), "exact names");',
        'static_assert(storage::kHistoryMaxFileBytes == 1048576UL, "1MB limit");',
        'static_assert(storage::kHistoryPreviewTailBytes == 65536UL, "64KB tail");',
        'static_assert(storage::kHistoryRamCapacity == 144U, "144 ram samples");',
        'storage::HistoryRingBuffer<storage::kHistoryRamCapacity> ring;',
    ])
    res = subprocess.run(
        [str(compiler), '-std=c++11', '-x', 'c++', '-Iinclude', '-fsyntax-only', '-'],
        input=probe,
        text=True,
        encoding='utf-8',
        capture_output=True,
        cwd=FIRMWARE_DIR,
    )
    assert res.returncode == 0, f'history_logic.h 编译检查失败：\n{res.stderr}'


def test_history_logic_invariants() -> None:
    """检查关键路径安全过滤、日期校验、字段清洗及禁止 f_mkfs 约束。"""
    hdr = (FIRMWARE_DIR / 'include' / 'storage' / 'history_logic.h').read_text(encoding='utf-8')
    for token in [
        'time,indoor_c,indoor_hum,outdoor_c,outdoor_hum,pressure_kpa,weather',
        'validateHistoryCsvPath',
        'isValidDateParam',
        'sanitizeCsvTextField',
        'extractRowDateDigits',
        'System Volume Information',
        'clock_v2',
        'RES_WRPRT',
    ]:
        # RES_WRPRT 在 tf_card_driver.cpp 中检查，其余在 history_logic.h 中检查
        if token != 'RES_WRPRT':
            assert token in hdr, f'history_logic.h 缺少 {token}'

    tf_src = (FIRMWARE_DIR / 'src' / 'hardware' / 'tf_card_driver.cpp').read_text(encoding='utf-8')
    assert 'f_mkfs' not in tf_src, '严禁调用 f_mkfs 自动格式化 TF 卡'
    assert 'RES_WRPRT' in tf_src, 'tf_card_driver.cpp 必须保留默认只读保护 RES_WRPRT'


def test_csv_parser_if_present() -> None:
    """当 web/src/utils/csvParser.ts 就绪后，调用 Node.js 实测 6 类 CSV 样本识别。"""
    parser_path = ROOT / 'web' / 'src' / 'utils' / 'csvParser.ts'
    if not parser_path.is_file():
        return
    node = shutil.which('node')
    if not node:
        return
    # 用 TypeScript 的转译器（来自 web/node_modules）把 csvParser.ts 转为临时 ESM/CJS 运行
    ts_dir = ROOT / 'web' / 'node_modules' / 'typescript'
    assert ts_dir.is_dir(), '缺少 web/node_modules/typescript'
    script = r"""
const fs = require('fs');
const path = require('path');
const ts = require(path.join(process.argv[1], 'web/node_modules/typescript'));
const src = fs.readFileSync(path.join(process.argv[1], 'web/src/utils/csvParser.ts'), 'utf8');
const transpiled = ts.transpileModule(src, {
  compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2020 },
}).outputText;
const mod = { exports: {} };
new Function('exports', 'require', 'module', transpiled)(mod.exports, require, mod);
const { parseHistoryCsv } = mod.exports;

function assert(cond, msg) { if (!cond) throw new Error(msg); }

// 1. 新版 clock_v2 标准表头
const v2 = parseHistoryCsv([
  'time,indoor_c,outdoor_c,outdoor_hum,pressure_kpa,weather',
  '2026-12-19 10:00:00,23.5,18.2,64,101.28,多云',
  '2026-12-19 10:10:00,23.6,,,101.25,多云',
].join('\n'), 'clock_v2/log_202612.csv');
assert(v2.format === 'v2', 'v2 format');
assert(!v2.guessed, 'v2 not guessed');
assert(v2.rows.length === 2, 'v2 rows');
assert(v2.rows[0].indoorC === 23.5 && v2.rows[0].outdoorC === 18.2 && v2.rows[0].pressureKpa === 101.28, 'v2 values');
assert(v2.rows[1].outdoorC === null && v2.rows[1].outdoorHum === null, 'v2 missing stays null');

// 2. 原厂 t.csv（6 列：time,loc,,inT,inH,inP）
const tc = parseHistoryCsv([
  '2025-05-01 08:00:00,柳州,,24.1,,101.10',
  '2025-05-01 08:10:00,柳州,,24.3,55,101.12',
].join('\n'), 't.csv');
assert(tc.format === 'legacy_t', 'legacy_t format: ' + tc.format);
assert(tc.rows.length === 2 && tc.rows[0].indoorC === 24.1 && tc.rows[0].pressureKpa === 101.1, 'legacy_t values');
assert(tc.rows[0].outdoorC === null, 'legacy_t no outdoor');

// 3. 原厂 w.csv（7 列：time,loc,outT,outH,inT,inH,inP）
const wc = parseHistoryCsv([
  '2025-05-01 08:00:00,柳州,20.5,72,24.1,,101.15',
].join('\n'), 'w.csv');
assert(wc.format === 'legacy_w', 'legacy_w format: ' + wc.format);
assert(wc.rows[0].outdoorC === 20.5 && wc.rows[0].outdoorHum === 72 && wc.rows[0].indoorC === 24.1 && wc.rows[0].pressureKpa === 101.15, 'legacy_w values');

// 4. 带中文表头 + hPa 气压自动换算 kPa
const zh = parseHistoryCsv([
  '时间,室内温度,室外温度,室外湿度,气压(hPa)',
  '2025-06-01 12:00:00,26.0,30.2,68,1008.5',
].join('\n'), '2025v.csv');
assert(zh.format === 'header_matched', 'zh header format: ' + zh.format);
assert(Math.abs(zh.rows[0].pressureKpa - 100.85) < 0.001, 'hPa -> kPa conversion');
assert(zh.warnings.some(w => w.includes('hPa')), 'hPa warning emitted');

// 5. 无表头未知旧 CSV 范围启发式推测
const guess = parseHistoryCsv([
  '2025-01-12 09:00:00,19.4,1013.2',
  '2025-01-12 09:10:00,19.6,1013.0',
].join('\n'), '2025v.csv');
assert(guess.format === 'heuristic' && guess.guessed, 'heuristic guessed');
assert(guess.rows[0].indoorC === 19.4 && Math.abs(guess.rows[0].pressureKpa - 101.32) < 0.001, 'heuristic values');

// 6. 畸形 CSV 降级保留原始行
const bad = parseHistoryCsv('not a valid csv\nhello world\n123,456', 'unknown.csv');
assert(bad.format === 'unrecognized' && bad.rows.length === 0 && bad.rawPreviewLines.length === 3, 'unrecognized fallback');

console.log('PASS: csvParser.ts 6/6 scenarios');
"""
    res = subprocess.run([node, '-e', script, str(ROOT)], text=True, encoding='utf-8', capture_output=True)
    assert res.returncode == 0, f'csvParser.ts 测试失败：\n{res.stdout}\n{res.stderr}'


def main() -> None:
    test_history_logic_cpp_syntax()
    test_history_logic_invariants()
    test_csv_parser_if_present()
    print('PASS: history_logic.h syntax, safety invariants, and CSV parser tests')


if __name__ == '__main__':
    main()

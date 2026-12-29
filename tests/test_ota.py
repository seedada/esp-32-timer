"""功能：离线校验 ota_logic.h 契约与前端纯 JS MD5 工具（RFC 1321 标准向量 + 分块边界）。

参数：可设 PLATFORMIO_CORE_DIR 指向已有工具链，默认使用项目 .pio-core。
用法：python -I -B -X utf8 tests/test_ota.py
"""
import os
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE_DIR = ROOT / 'firmware'
PIO_CORE_DIR = Path(os.environ.get('PLATFORMIO_CORE_DIR', str(ROOT / '.pio-core')))


def test_ota_logic_cpp_syntax() -> None:
    name = 'xtensa-esp32-elf-g++.exe' if os.name == 'nt' else 'xtensa-esp32-elf-g++'
    compiler = PIO_CORE_DIR.resolve() / 'packages' / 'toolchain-xtensa-esp32' / 'bin' / name
    assert compiler.is_file(), f'未找到 Xtensa 编译器：{compiler}'
    probe = '\n'.join([
        '#include "ota/ota_logic.h"',
        'static_assert(ota::kMinFirmwareBytes == 65536UL, "min size");',
        'static_assert(ota::kMaxFirmwareBytes == 4194304UL, "max size");',
        'static_assert(ota::kAutoConfirmDelayMs == 15000UL, "confirm 15s");',
        'static_assert(ota::kRebootDelayMs == 1500UL, "reboot delay");',
        # 直接编译生产分片决策，丢失应答时只能确认，不能向备用槽重复追加。
        'using namespace ota;',
        'static_assert(chunkAction(0, 0, 16384, 65537) == ChunkAction::Write, "first");',
        'static_assert(chunkAction(512, 512, 1024, 65537) == ChunkAction::Write, "grow");',
        'static_assert(chunkAction(1536, 1536, 512, 65537) == ChunkAction::Write, "shrink");',
        'static_assert(chunkAction(1536, 512, 1024, 65537) == ChunkAction::Ack, "resume");',
        'static_assert(chunkAction(0, 0, 1536, 65537) == ChunkAction::Reject, "invalid size");',
        'static_assert(chunkAction(0, 0, 32768, 65537) == ChunkAction::Reject, "oversized");',
        'static_assert(chunkAction(16384, 0, 16384, 65537) == ChunkAction::Ack, "lost ack");',
        'static_assert(chunkAction(16384, 32768, 16384, 65537) == ChunkAction::Reject, "gap");',
        'static_assert(chunkAction(16384, 1, 16384, 65537) == ChunkAction::Reject, "overlap");',
        'static_assert(chunkAction(0, 0, 100, 65537) == ChunkAction::Reject, "partial");',
        'static_assert(chunkAction(65536, 65536, 1, 65537) == ChunkAction::Write, "tail");',
        'static_assert(chunkAction(65537, 65536, 1, 65537) == ChunkAction::Ack, "tail ack");',
        'static_assert(chunkAction(65537, 65537, 0, 65537) == ChunkAction::Reject, "empty");',
        'static_assert(chunkAction(0, 0xffffffff, 1, 65537) == ChunkAction::Reject, "overflow");',
        'static_assert(!sessionExpired(179999, 0) && sessionExpired(180000, 0), "expire");',
        'static_assert(!sessionExpired(100, 0xfffffff0), "millis wrap");',
    ])
    res = subprocess.run(
        [str(compiler), '-std=c++11', '-x', 'c++', '-Iinclude', '-fsyntax-only', '-'],
        input=probe,
        text=True,
        encoding='utf-8',
        capture_output=True,
        cwd=FIRMWARE_DIR,
    )
    assert res.returncode == 0, f'ota_logic.h 编译检查失败：\n{res.stderr}'


def test_ota_safety_invariants() -> None:
    ota_src = FIRMWARE_DIR / 'src' / 'ota' / 'ota_service.cpp'
    if not ota_src.is_file():
        return
    text = ota_src.read_text(encoding='utf-8')
    assert 'Update.end(false)' in text, '禁止传 evenIfRemaining=true 允许截断写入'
    assert 'validateEsp32ImageHeader' in text, '首包必须校验 ESP32 镜像头'
    assert 'normalizeMd5Hex' in text, '必须把 MD5 转成小写匹配 Updater.cpp'
    assert 'esp_ota_mark_app_valid_cancel_rollback' in text, '必须支持试运行确认取消回滚'
    assert 'f_mkfs' not in text


def test_js_md5_vectors() -> None:
    md5_path = ROOT / 'web' / 'src' / 'utils' / 'md5.ts'
    if not md5_path.is_file():
        return
    node = shutil.which('node')
    if not node:
        return
    script = r"""
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');
const ts = require(path.join(process.argv[1], 'web/node_modules/typescript'));
const src = fs.readFileSync(path.join(process.argv[1], 'web/src/utils/md5.ts'), 'utf8');
const transpiled = ts.transpileModule(src, {
  compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2020 },
}).outputText;
const mod = { exports: {} };
new Function('exports', 'require', 'module', transpiled)(mod.exports, require, mod);
const { computeBufferMd5Hex } = mod.exports;

const cases = [
  ['', 'd41d8cd98f00b204e9800998ecf8427e'],
  ['a', '0cc175b9c0f1b6a831c399e269772661'],
  ['abc', '900150983cd24fb0d6963f7d28e17f72'],
  ['message digest', 'f96b697d7cb7938d525a2f31aaf161d0'],
  ['abcdefghijklmnopqrstuvwxyz', 'c3fcd3d76192e4007dfb496cca67e13b'],
  ['天气时钟v2-OTA-MD5边界测试-' + 'X'.repeat(133), null],
];
for (const [text, expected] of cases) {
  const buf = Buffer.from(text, 'utf8');
  const got = computeBufferMd5Hex(buf.buffer.slice(buf.byteOffset, buf.byteOffset + buf.byteLength));
  const want = expected || crypto.createHash('md5').update(buf).digest('hex');
  if (got !== want) throw new Error(`MD5 mismatch for len=${buf.length}: got=${got} want=${want}`);
}
console.log('PASS: md5.ts RFC 1321 + boundary vectors');
"""
    res = subprocess.run([node, '-e', script, str(ROOT)], text=True, encoding='utf-8', capture_output=True)
    assert res.returncode == 0, f'md5.ts 测试失败：\n{res.stdout}\n{res.stderr}'


def main() -> None:
    test_ota_logic_cpp_syntax()
    test_ota_safety_invariants()
    test_js_md5_vectors()
    # 在内存中模拟设备收片和应答丢失，不向局域网发送任何升级请求。
    subprocess.run(['node', 'tests/ota_upload.cjs'], cwd=ROOT, check=True)
    subprocess.run(['node', 'tests/ota_weak.cjs'], cwd=ROOT, check=True)
    print('PASS: OTA chunk boundaries, resume, safety invariants and JS MD5 tests')


if __name__ == '__main__':
    main()

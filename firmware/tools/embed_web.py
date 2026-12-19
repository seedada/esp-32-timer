"""功能：在固件编译前把 ../web/dist 静态文件逐个 Gzip 压缩，并生成轻量 .incbin 资源索引。

参数：由 PlatformIO pre:tools/embed_web.py 自动调用，也可单独执行以预生成内嵌资源。
用法：python -X utf8 firmware/tools/embed_web.py。
原因：使用汇编 .incbin 直接链接 Gzip 字节到 .rodata，避免生成数千行 C 字节数组导致编译缓慢和超行。
"""
import gzip
import hashlib
import mimetypes
from pathlib import Path

MIME_OVERRIDES = {
    '.html': 'text/html; charset=utf-8',
    '.js': 'application/javascript; charset=utf-8',
    '.css': 'text/css; charset=utf-8',
    '.json': 'application/json; charset=utf-8',
    '.svg': 'image/svg+xml',
    '.ico': 'image/x-icon',
    '.png': 'image/png',
    '.woff2': 'font/woff2',
}


def resolve_mime(file_path: Path) -> str:
    """功能：按后缀返回浏览器可识别的 Content-Type。参数：file_path 源文件路径。"""
    suffix = file_path.suffix.lower()
    if suffix in MIME_OVERRIDES:
        return MIME_OVERRIDES[suffix]
    guessed, _ = mimetypes.guess_type(file_path.name)
    return guessed or 'application/octet-stream'


def generate_web_assets(firmware_dir: Path) -> dict:
    """功能：压缩 ../web/dist 并写出 generated_web/*.gz 与 src/web_assets_table.cpp。

    参数：firmware_dir 固件工程根目录（包含 platformio.ini）。
    返回：含文件清单与总压缩字节数的汇总字典，供构建日志和校验脚本复用。
    """
    web_dist = (firmware_dir.parent / 'web' / 'dist').resolve()
    index_file = web_dist / 'index.html'
    if not index_file.is_file():
        raise RuntimeError(f'缺少前端构建产物：{index_file}，请先在 web/ 目录执行 pnpm build')

    out_bin_dir = firmware_dir / 'generated_web'
    out_bin_dir.mkdir(parents=True, exist_ok=True)
    for stale in out_bin_dir.glob('asset_*.gz'):
        stale.unlink()

    files = sorted(p for p in web_dist.rglob('*') if p.is_file())
    entries = []
    manifest_hash = hashlib.sha256()

    for idx, src_file in enumerate(files):
        rel = src_file.relative_to(web_dist).as_posix()
        route = '/' + rel
        raw = src_file.read_bytes()
        # 固定 mtime=0，确保相同前端构建生成字节级一致的 Gzip 与固件哈希
        gz_bytes = gzip.compress(raw, compresslevel=9, mtime=0)
        gz_name = f'asset_{idx}.gz'
        (out_bin_dir / gz_name).write_bytes(gz_bytes)

        etag = '"' + hashlib.sha256(gz_bytes).hexdigest()[:16] + '"'
        manifest_hash.update(route.encode('utf-8'))
        manifest_hash.update(gz_bytes)
        entries.append({
            'index': idx,
            'route': route,
            'mime': resolve_mime(src_file),
            'etag': etag,
            'gz_name': gz_name,
            'raw_size': len(raw),
            'gz_size': len(gz_bytes),
        })

    bundle_digest = manifest_hash.hexdigest()[:16]
    lines = [
        '// 由 tools/embed_web.py 自动生成，请勿手工修改。',
        f'// bundle-sha256-prefix: {bundle_digest}',
        '#include "web_assets.h"',
        '#include <string.h>',
        '',
        'extern "C" {',
    ]
    for item in entries:
        idx = item['index']
        lines.append(f'extern const uint8_t web_asset_{idx}_start[];')
        lines.append(f'extern const uint8_t web_asset_{idx}_end[];')
    lines.append('}')
    lines.append('')

    for item in entries:
        idx = item['index']
        gz_name = item['gz_name']
        # 通过纯 ASCII 文件名 + -Wa,-Igenerated_web 规避 Windows 含中文绝对路径导致的汇编器报错
        lines.extend([
            'asm(',
            '  ".section .rodata\\n"',
            '  ".balign 4\\n"',
            f'  ".global web_asset_{idx}_start\\n"',
            f'  "web_asset_{idx}_start:\\n"',
            f'  ".incbin \\"{gz_name}\\"\\n"',
            f'  ".global web_asset_{idx}_end\\n"',
            f'  "web_asset_{idx}_end:\\n"',
            '  ".previous\\n"',
            ');',
            '',
        ])

    lines.append('namespace {')
    lines.append('const WebAssetEntry kWebAssets[] = {')
    for item in entries:
        idx = item['index']
        route = item['route']
        mime = item['mime']
        etag = item['etag'].replace('"', '\\"')
        gz_size = item['gz_size']
        lines.append(
            f'  {{"{route}", "{mime}", "{etag}", web_asset_{idx}_start, {gz_size}U}},'
        )
    lines.append('};')
    lines.append('}  // namespace')
    lines.append('')
    lines.append('const WebAssetEntry* findWebAsset(const char* route) {')
    lines.append('  if (!route) return nullptr;')
    lines.append('  for (const WebAssetEntry& entry : kWebAssets) {')
    lines.append('    if (strcmp(entry.route, route) == 0) return &entry;')
    lines.append('  }')
    lines.append('  return nullptr;')
    lines.append('}')
    lines.append('')
    lines.append('size_t webAssetCount() { return sizeof(kWebAssets) / sizeof(kWebAssets[0]); }')
    lines.append('')
    lines.append('size_t webAssetTotalGzipBytes() {')
    lines.append('  size_t total = 0;')
    lines.append('  for (const WebAssetEntry& entry : kWebAssets) total += entry.gzipLength;')
    lines.append('  return total;')
    lines.append('}')
    lines.append('')

    target_cpp = firmware_dir / 'src' / 'web_assets_table.cpp'
    new_content = '\n'.join(lines)
    # 内容未变时不覆写，保留 SCons 增量编译缓存
    if not target_cpp.exists() or target_cpp.read_text(encoding='utf-8') != new_content:
        target_cpp.write_text(new_content, encoding='utf-8', newline='\n')

    total_gz = sum(item['gz_size'] for item in entries)
    total_raw = sum(item['raw_size'] for item in entries)
    print(f'Embedded web: {len(entries)} files, raw={total_raw} B, gzip={total_gz} B, digest={bundle_digest}')
    return {'files': entries, 'total_raw': total_raw, 'total_gzip': total_gz, 'digest': bundle_digest}


try:
    Import('env')  # type: ignore[name-defined]
    generate_web_assets(Path(env.subst('$PROJECT_DIR')))  # type: ignore[name-defined]
except NameError:
    if __name__ == '__main__':
        generate_web_assets(Path(__file__).resolve().parents[1])

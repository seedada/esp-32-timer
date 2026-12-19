"""功能：为 PlatformIO 大体积工具链包提供分块断点重试下载，随后执行标准 PlatformIO 命令。

参数：命令行参数原样透传给 PlatformIO CLI；环境变量 PLATFORMIO_CORE_DIR 控制隔离目录。
用法：.venv/Scripts/python.exe -X utf8 scripts/pio_resilient.py run -d firmware
原因：ESP32 工具链包体积较大，国内网络单连接下载易中断；文件校验仍由 PlatformIO 官方执行。
"""
import os
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

os.environ['PYTHONUTF8'] = '1'

from platformio.__main__ import main  # noqa: E402
from platformio.http import HTTPSession  # noqa: E402
from platformio.package.download import FileDownloader  # noqa: E402

ORIGINAL_START = FileDownloader.start


def chunked_start(self, with_progress=True, silent=False):
    """功能：超过 8MB 的包改用 2MB 并发分块下载与重试。参数：与 FileDownloader.start 一致。"""
    size = self.get_size()
    if size < 8 * 1024 * 1024:
        return ORIGINAL_START(self, with_progress, silent)

    url = self._http_response.url
    self._http_response.close()
    destination = Path(self.get_filepath())
    chunk_size = 2 * 1024 * 1024
    offsets = list(range(0, size, chunk_size))

    def fetch_part(offset: int) -> Path:
        end = min(size - 1, offset + chunk_size - 1)
        part_path = destination.with_name(f'{destination.name}.part-{offset}')
        for attempt in range(6):
            try:
                with HTTPSession() as session:
                    headers = {'Range': f'bytes={offset}-{end}'}
                    with session.get(url, headers=headers, stream=True, timeout=45) as resp:
                        expected_range = f'bytes {offset}-{end}/{size}'
                        if resp.status_code != 206 or resp.headers.get('Content-Range') != expected_range:
                            raise RuntimeError('上游未返回预期的分段范围')
                        with part_path.open('wb') as out:
                            for block in resp.iter_content(65536):
                                out.write(block)
                if part_path.stat().st_size != end - offset + 1:
                    raise RuntimeError('分块长度不完整')
                return part_path
            except Exception:
                if attempt == 5:
                    raise
                time.sleep(min(attempt + 1, 5))
        raise RuntimeError('分块下载失败')

    print(f'分块下载 {size // 1024 // 1024} MiB（4 并发）...', flush=True)
    with ThreadPoolExecutor(max_workers=4) as pool:
        with destination.open('wb') as merged:
            for idx, part in enumerate(pool.map(fetch_part, offsets)):
                with part.open('rb') as src:
                    while block := src.read(65536):
                        merged.write(block)
                part.unlink()
                if (idx + 1) % 8 == 0 or idx + 1 == len(offsets):
                    print(f'下载进度 {idx + 1}/{len(offsets)}', flush=True)
    return True


FileDownloader.start = chunked_start

if __name__ == '__main__':
    sys.exit(main())

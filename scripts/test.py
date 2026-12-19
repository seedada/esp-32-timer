"""功能：逐个运行 tests/test_*.py，保留各脚本自己的测试入口和退出码检查。

参数：无命令行参数。PLATFORMIO_CORE_DIR 可指定已有工具链目录，默认项目 .pio-core。
用法：python -X utf8 scripts/test.py
"""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main() -> int:
    """无参数。独立进程避免测试间共享导入状态；任一失败或未发现测试时返回 1。"""
    python = ROOT / '.venv' / ('Scripts/python.exe' if os.name == 'nt' else 'bin/python')
    tests = sorted((ROOT / 'tests').glob('test_*.py'))
    if not tests:
        print('未找到 tests/test_*.py', file=sys.stderr)
        return 1

    # 子进程切换到项目根目录前先解析相对路径，避免从其他目录调用时找错工具链。
    env = os.environ.copy()
    core = env.get('PLATFORMIO_CORE_DIR', '').strip()
    env['PLATFORMIO_CORE_DIR'] = str(Path(core).resolve() if core else ROOT / '.pio-core')
    failed = []
    for test in tests:
        print(f'==> {test.name}', flush=True)
        command = [python if python.is_file() else sys.executable, '-B', '-X', 'utf8', test]
        if subprocess.run(command, cwd=ROOT, env=env).returncode:
            failed.append(test.name)
    if failed:
        print('失败：' + '、'.join(failed), file=sys.stderr)
        return 1
    print(f'{len(tests)} 项测试通过')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

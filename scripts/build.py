"""功能：一键编排前端构建、隔离 PlatformIO 环境准备、ESP32 离线编译与产物完整性校验。

参数：--skip-web 跳过 pnpm 前端构建（仅在 web/dist 已存在时使用）。
用法：python -X utf8 scripts/build.py
范围：仅执行离线构建与静态验证，绝不执行 upload/monitor，不连接或修改设备。
"""
import argparse
import contextlib
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WEB_DIR = ROOT / 'web'
VENV_DIR = ROOT / '.venv'
VENV_PYTHON = VENV_DIR / ('Scripts/python.exe' if os.name == 'nt' else 'bin/python')
PIO_CORE_DIR = ROOT / '.pio-core'


def run_step(cmd: list[str], cwd: Path, env: dict[str, str], label: str) -> None:
    """功能：执行子进程并校验退出码，失败直接中止构建。参数：cmd 命令、cwd 目录、env 环境变量、label 步骤名。"""
    print(f'==> {label}', flush=True)
    result = subprocess.run(cmd, cwd=str(cwd), env=env)
    if result.returncode != 0:
        raise RuntimeError(f'{label}失败（退出码 {result.returncode}）')


@contextlib.contextmanager
def ascii_workspace_root(target: Path):
    """功能：当 Windows 工作区路径含中文时，用临时 subst 盘符提供纯 ASCII 视图并在结束后卸载。

    参数：target 工程根目录（weather-clock-v2）。
    原因：ESP32 工具链中的 MinGW GCC 8.4 无法读取含非 ASCII 路径的 @response 文件与 -I 参数。
    """
    resolved = target.resolve()
    if os.name != 'nt' or str(resolved).isascii():
        yield resolved
        return

    chosen = None
    for letter in 'WVUTSRQPONMZYX':
        candidate = f'{letter}:'
        if not Path(candidate + '\\').exists():
            chosen = candidate
            break
    if not chosen:
        raise RuntimeError('未找到可用于临时映射的空闲盘符')

    res = subprocess.run(['subst', chosen, str(resolved)], capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f'临时盘符映射失败：{res.stderr.strip() or res.stdout.strip()}')
    try:
        yield Path(chosen + '\\')
    finally:
        subprocess.run(['subst', chosen, '/D'], capture_output=True, text=True)


def prepare_venv(env: dict[str, str]) -> None:
    """在生成证书前准备工程依赖，不要求系统 Python 已安装 certifi。

    参数：env 为构建子进程的环境变量。用法：prepare_venv(os.environ.copy())。
    先用本地安装记录解析完整依赖树，只有缺包或版本不符才允许 pip 访问索引。
    """
    if not VENV_PYTHON.is_file():
        run_step([sys.executable, '-m', 'venv', str(VENV_DIR)], ROOT, env, '创建隔离 Python 虚拟环境')
    install = [
        str(VENV_PYTHON), '-X', 'utf8', '-m', 'pip', 'install', '--disable-pip-version-check',
        '--no-warn-script-location', '-r', str(ROOT / 'requirements.txt'),
    ]
    probe = subprocess.run([*install, '--no-index', '--quiet'], cwd=ROOT, env=env, capture_output=True)
    if probe.returncode != 0:
        run_step(install, ROOT, env, '安装工程 Python 依赖')


def main() -> int:
    parser = argparse.ArgumentParser(description='天气时钟 v2 离线构建脚本')
    parser.add_argument('--skip-web', action='store_true', help='跳过前端 pnpm 构建')
    parser.add_argument('--diagnostic', action='store_true', help='启用只读 /diag 耗时诊断页')
    args = parser.parse_args()

    env = os.environ.copy()
    env['PYTHONUTF8'] = '1'
    raw_pio_core = env.get('PLATFORMIO_CORE_DIR', '').strip()
    external_pio_core = Path(raw_pio_core).resolve() if raw_pio_core else None
    if external_pio_core is None:
        PIO_CORE_DIR.mkdir(parents=True, exist_ok=True)
    else:
        external_pio_core.mkdir(parents=True, exist_ok=True)

    prepare_venv(env)
    # 先同步共享资源，确保前端与固件使用同一份设计令牌。
    run_step(
        [str(VENV_PYTHON), '-X', 'utf8', str(ROOT / 'firmware' / 'tools' / 'generate_ui_tokens.py')],
        ROOT,
        env,
        '生成双端共享设计令牌（RGB565 / RGB888）',
    )
    run_step(
        [str(VENV_PYTHON), '-X', 'utf8', str(ROOT / 'firmware' / 'tools' / 'generate_ui_fonts.py')],
        ROOT,
        env,
        '准备内嵌平滑数字与中文 UI 子集字库',
    )
    run_step(
        [str(VENV_PYTHON), '-X', 'utf8', str(ROOT / 'firmware' / 'tools' / 'generate_root_cas.py')],
        ROOT,
        env,
        '同步内置 5 张天气源长期根证书',
    )

    # 1. 构建 Vue 3 管理后台静态资源
    if not args.skip_web:
        pnpm = shutil.which('pnpm.cmd') or shutil.which('pnpm')
        if not pnpm:
            raise RuntimeError('未找到 pnpm，请确认 Node.js / pnpm 已在 PATH 中')
        if not (WEB_DIR / 'node_modules').is_dir():
            run_step([pnpm, 'install'], WEB_DIR, env, '安装前端依赖')
        run_step([pnpm, 'build'], WEB_DIR, env, '构建 Vue 3 管理后台')

    # 2. 在纯 ASCII 路径视图下执行离线编译与全套产物校验
    with contextlib.ExitStack() as stack:
        build_root = stack.enter_context(ascii_workspace_root(ROOT))
        if external_pio_core is not None:
            build_pio_core = stack.enter_context(ascii_workspace_root(external_pio_core))
        else:
            build_pio_core = build_root / '.pio-core'
        build_env = env.copy()
        # 只传给本次 PlatformIO 子进程，下次不带 --diagnostic 时仍构建普通固件。
        if args.diagnostic:
            build_env['PLATFORMIO_BUILD_FLAGS'] = (env.get('PLATFORMIO_BUILD_FLAGS', '') + ' -DCLOCK_LATENCY=1').strip()
        build_env['PLATFORMIO_CORE_DIR'] = str(build_pio_core)
        # 固定版本的构建无需遥测或定期查询新版本；PlatformIO 6.1.18 的间隔单位为天，0 会每次检查。
        build_env['PLATFORMIO_SETTING_ENABLE_TELEMETRY'] = 'false'
        build_env['PLATFORMIO_SETTING_CHECK_PLATFORMIO_INTERVAL'] = '36500'
        build_venv_py = build_root / VENV_PYTHON.relative_to(ROOT)
        build_fw_dir = build_root / 'firmware'

        run_step(
            [
                str(build_venv_py),
                '-X',
                'utf8',
                str(build_root / 'scripts' / 'pio_resilient.py'),
                'run',
                '-d',
                str(build_fw_dir),
                '-e',
                'esp32dev_16mb',
            ],
            build_root,
            build_env,
            '编译 ESP32 固件（16MB + 内嵌网页）',
        )

        run_step(
            [str(build_venv_py), '-X', 'utf8', str(build_root / 'scripts' / 'verify_build.py')],
            build_root,
            build_env,
            '校验固件镜像、16MB 引导头、分区表与硬件驱动补丁',
        )

    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except Exception as exc:
        print(f'ERROR: {exc}', file=sys.stderr, flush=True)
        sys.exit(1)

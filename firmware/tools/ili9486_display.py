"""将已核对的并口命令表应用到 TFT_eSPI 2.5.43，避免直接维护依赖副本。
参数：env 由 PlatformIO 提供。用法：platformio.ini 中 post:tools/ili9486_display.py。
"""
import hashlib
from pathlib import Path

Import('env')  # type: ignore[name-defined]
root = Path(env.subst('$PROJECT_DIR'))
lib = Path(env.subst('$PROJECT_LIBDEPS_DIR')) / env.subst('$PIOENV') / 'TFT_eSPI'
if '#define TFT_ESPI_VERSION "2.5.43"' not in (lib / 'TFT_eSPI.h').read_text(encoding='utf-8'):
    raise RuntimeError('请先核对新版 TFT_eSPI 的复位及 commandList 语义')

source = (root / 'include/hardware/ili9486_init.h').read_bytes()
if hashlib.sha256(source.replace(b'\r\n', b'\n')).hexdigest() != '537ccc0879970134c3b1fdb9cfb3c3f6620acecaab00678e2e5d08a711a8f5f3':
    raise RuntimeError('ILI9486 初始化已变更，请先核对上游来源、许可及命令表')
target = lib / 'TFT_Drivers/ILI9486_Init.h'
current = target.read_bytes()
if current != source:
    # 除上游原版外，只接受本项目旧缓存的一次性迁移；不覆盖用户自行调整的电源参数。
    if hashlib.sha256(current).hexdigest() not in {
        '136246927c9a5fcb7da647b5fe0a06141912cfb8fdfe9cdf65dee90d90c8d7df',
        'b7d6195bec8473940c690bdd859e94536e67dd39423f01fa5b03a51871720bfc',
    } and hashlib.sha256(current.replace(b'\r\n', b'\n')).hexdigest() not in {
        '25b747815975677bddbe0f1cedba94d146a99348fc55152f6a659d7d7748587a',  # 上版开源初始化
        hashlib.sha256(source.replace(b'\r\n', b'\n')).hexdigest(),
    }:
        raise RuntimeError('ILI9486_Init.h 来源未知，已停止构建')
    target.write_bytes(source)
print('LovyanGFX ILI9486: TFT_eSPI 2.5.43 / 8-bit parallel RGB565')

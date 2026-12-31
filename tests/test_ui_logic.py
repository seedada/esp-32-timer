"""功能：校验定时浅/深色切换、每日定时息屏调度、单键存储编解码、接口契约与布局像素守恒。

参数：可设 PLATFORMIO_CORE_DIR 指向已有工具链目录，默认使用项目 .pio-core。
用法：python -X utf8 tests/test_ui_logic.py
"""
import json
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE_DIR = ROOT / 'firmware'
PIO_CORE_DIR = Path(os.environ.get('PLATFORMIO_CORE_DIR', str(ROOT / '.pio-core')))


def find_xtensa_compiler() -> Path:
    name = 'xtensa-esp32-elf-g++.exe' if os.name == 'nt' else 'xtensa-esp32-elf-g++'
    compiler = PIO_CORE_DIR.resolve() / 'packages' / 'toolchain-xtensa-esp32' / 'bin' / name
    assert compiler.is_file(), f'未找到 Xtensa 编译器：{compiler}'
    return compiler


def test_firmware_schedule_cpp_constexpr() -> None:
    """用 Xtensa 交叉编译器在编译期直接执行固件真实 ui_schedule.h 调度与编解码逻辑。

    说明：主机无原生 C++ 编译器，此处执行的是真实生产头文件的 C++14 constexpr 静态断言，
    而非复制 Python 算法；运行期端到端行为由前端 Node 测试及完整固件构建共同覆盖。
    """
    compiler = find_xtensa_compiler()
    probe = r'''
#include "ui/ui_schedule.h"

using namespace ui;

// 默认值检查
constexpr bool checkDefaults() {
  UiConfig cfg{};
  UiRuntimeState rt{};
  return !cfg.screenOffEnabled &&
         cfg.screenOffStartMinutes == 1380U &&
         cfg.screenOffEndMinutes == 420U &&
         !rt.screenOff;
}
static_assert(checkDefaults(), "UiConfig/UiRuntimeState screen-off defaults");

// 共用区间判断：起点包含、终点不包含、相等为 false、跨午夜支持
static_assert(!isInDailyWindow(1380, 420, 1379), "23:00-07:00 at 22:59");
static_assert(isInDailyWindow(1380, 420, 1380), "23:00-07:00 at 23:00");
static_assert(isInDailyWindow(1380, 420, 0), "23:00-07:00 at 00:00");
static_assert(isInDailyWindow(1380, 420, 419), "23:00-07:00 at 06:59");
static_assert(!isInDailyWindow(1380, 420, 420), "23:00-07:00 at 07:00");

static_assert(!isInDailyWindow(780, 840, 779), "13:00-14:00 at 12:59");
static_assert(isInDailyWindow(780, 840, 780), "13:00-14:00 at 13:00");
static_assert(isInDailyWindow(780, 840, 839), "13:00-14:00 at 13:59");
static_assert(!isInDailyWindow(780, 840, 840), "13:00-14:00 at 14:00");

// 00:00 起止边界
static_assert(!isInDailyWindow(0, 360, 1439), "00:00-06:00 at 23:59");
static_assert(isInDailyWindow(0, 360, 0), "00:00-06:00 at 00:00");
static_assert(isInDailyWindow(0, 360, 359), "00:00-06:00 at 05:59");
static_assert(!isInDailyWindow(0, 360, 360), "00:00-06:00 at 06:00");

static_assert(!isInDailyWindow(1320, 0, 1319), "22:00-00:00 at 21:59");
static_assert(isInDailyWindow(1320, 0, 1320), "22:00-00:00 at 22:00");
static_assert(isInDailyWindow(1320, 0, 1439), "22:00-00:00 at 23:59");
static_assert(!isInDailyWindow(1320, 0, 0), "22:00-00:00 at 00:00");

// 起止相等不命中
static_assert(!isInDailyWindow(0, 0, 0), "equal 00:00");
static_assert(!isInDailyWindow(780, 780, 780), "equal 13:00");

// 息屏开关、校时、试看与亮度解析组合
constexpr bool checkScreenOffAndBrightness() {
  UiConfig cfg{};
  cfg.appearanceMode = AppearanceMode::Auto;
  cfg.lightStartMinutes = 420;
  cfg.darkStartMinutes = 1140;
  cfg.fallbackTheme = ThemeKind::Dark;
  cfg.autoBrightness = true;
  cfg.dayBrightness = 900;
  cfg.nightBrightness = 260;
  cfg.screenOffEnabled = true;
  cfg.screenOffStartMinutes = 1380;
  cfg.screenOffEndMinutes = 420;

  // 未校时不息屏；校时后进入 23:00 立即息屏
  if (isScreenOffActive(cfg, false, 1380, false)) return false;
  if (!isScreenOffActive(cfg, true, 1380, false)) return false;
  if (!isScreenOffActive(cfg, true, 0, false)) return false;
  if (!isScreenOffActive(cfg, true, 419, false)) return false;
  if (isScreenOffActive(cfg, true, 420, false)) return false;
  if (isScreenOffActive(cfg, true, 1379, false)) return false;

  // 息屏时 appliedBrightness = 0，区间外恢复自动调光
  if (resolveAppliedBrightness(cfg, ThemeKind::Dark, false, false, 1000, true) != 0U) return false;
  if (resolveAppliedBrightness(cfg, ThemeKind::Dark, false, false, 1000, false) != 260U) return false;
  if (resolveAppliedBrightness(cfg, ThemeKind::Light, false, false, 1000, false) != 900U) return false;

  // 固定亮度模式：区间内息屏为 0，区间外始终使用 dayBrightness
  cfg.autoBrightness = false;
  if (resolveAppliedBrightness(cfg, ThemeKind::Dark, false, false, 1000, true) != 0U) return false;
  if (resolveAppliedBrightness(cfg, ThemeKind::Dark, false, false, 1000, false) != 900U) return false;

  // 试看期间临时亮屏（不息屏），且试看亮度下限仍保持 kMinSafeBrightness
  if (isScreenOffActive(cfg, true, 1380, true)) return false;
  if (resolveAppliedBrightness(cfg, ThemeKind::Dark, true, true, 10, true) != kMinSafeBrightness) return false;
  if (resolveAppliedBrightness(cfg, ThemeKind::Light, true, true, 800, false) != 800U) return false;

  // 试看中跨入 23:00 不提前灭；试看结束仍在 00:10 则灭；跨出至 07:00 则亮
  if (isScreenOffActive(cfg, true, 1380, true)) return false;
  if (!isScreenOffActive(cfg, true, 10, false)) return false;
  if (isScreenOffActive(cfg, true, 420, false)) return false;

  // 开关关闭后同一时刻立即亮屏
  cfg.screenOffEnabled = false;
  if (isScreenOffActive(cfg, true, 1380, false)) return false;

  // 同日 13:00-14:00
  cfg.screenOffEnabled = true;
  cfg.screenOffStartMinutes = 780;
  cfg.screenOffEndMinutes = 840;
  if (isScreenOffActive(cfg, true, 779, false)) return false;
  if (!isScreenOffActive(cfg, true, 780, false)) return false;
  if (!isScreenOffActive(cfg, true, 839, false)) return false;
  if (isScreenOffActive(cfg, true, 840, false)) return false;

  // 原有主题解析和回退规则不受影响
  if (resolveEffectiveTheme(cfg, false, 600, false, ThemeKind::Light) != ThemeKind::Dark) return false;
  if (resolveEffectiveTheme(cfg, true, 600, false, ThemeKind::Dark) != ThemeKind::Light) return false;
  if (resolveEffectiveTheme(cfg, true, 1200, false, ThemeKind::Light) != ThemeKind::Dark) return false;
  if (resolveEffectiveTheme(cfg, true, 1200, true, ThemeKind::Light) != ThemeKind::Light) return false;

  // 普通亮度下限未被破坏
  cfg.dayBrightness = 0;
  if (resolveAppliedBrightness(cfg, ThemeKind::Light, false, false, 1000, false) != kMinSafeBrightness) return false;
  return true;
}
static_assert(checkScreenOffAndBrightness(), "screen-off schedule and brightness rules");

// 单键 uint32_t 编解码与异常数据保护
constexpr bool checkPackUnpackAndSanitize() {
  UiConfig cfg{};
  cfg.appearanceMode = AppearanceMode::Light;
  cfg.dayBrightness = 777;
  cfg.screenOffEnabled = true;
  cfg.screenOffStartMinutes = 1380;
  cfg.screenOffEndMinutes = 420;
  const uint32_t packed = packScreenOffSchedule(cfg);
  // 低 11 位 start，11-21 位 end，22 位 enabled，高位为 0
  if ((packed & 0x7FFU) != 1380U) return false;
  if (((packed >> 11) & 0x7FFU) != 420U) return false;
  if (((packed >> 22) & 0x1U) != 1U) return false;
  if ((packed >> 23) != 0U) return false;

  UiConfig loaded{};
  loaded.appearanceMode = AppearanceMode::Light;
  loaded.dayBrightness = 777;
  if (!unpackScreenOffSchedule(packed, loaded)) return false;
  if (!loaded.screenOffEnabled || loaded.screenOffStartMinutes != 1380U || loaded.screenOffEndMinutes != 420U) return false;

  // 保留位异常：禁用并恢复默认时段，不破坏主题与亮度
  UiConfig badReserved = loaded;
  if (unpackScreenOffSchedule(packed | (1UL << 23), badReserved)) return false;
  if (badReserved.screenOffEnabled || badReserved.screenOffStartMinutes != 1380U || badReserved.screenOffEndMinutes != 420U) return false;
  if (badReserved.appearanceMode != AppearanceMode::Light || badReserved.dayBrightness != 777U) return false;

  // 分钟越界（start=1440）：禁用并恢复默认时段
  UiConfig badRange = loaded;
  const uint32_t rawOutOfRange = (1UL << 22) | (420UL << 11) | 1440UL;
  if (unpackScreenOffSchedule(rawOutOfRange, badRange)) return false;
  if (badRange.screenOffEnabled || badRange.screenOffStartMinutes != 1380U || badRange.screenOffEndMinutes != 420U) return false;

  // 启用且同刻：禁用并恢复默认时段
  UiConfig badEqual = loaded;
  const uint32_t rawEqual = (1UL << 22) | (600UL << 11) | 600UL;
  if (unpackScreenOffSchedule(rawEqual, badEqual)) return false;
  if (badEqual.screenOffEnabled || badEqual.screenOffStartMinutes != 1380U || badEqual.screenOffEndMinutes != 420U) return false;

  // 关闭时保留自定义有效时段
  UiConfig disabledCustom{};
  disabledCustom.screenOffEnabled = false;
  disabledCustom.screenOffStartMinutes = 60;
  disabledCustom.screenOffEndMinutes = 300;
  UiConfig decodedDisabled{};
  if (!unpackScreenOffSchedule(packScreenOffSchedule(disabledCustom), decodedDisabled)) return false;
  if (decodedDisabled.screenOffEnabled || decodedDisabled.screenOffStartMinutes != 60U || decodedDisabled.screenOffEndMinutes != 300U) return false;

  // sanitizeUiConfig 对越界或启用同刻恢复默认
  UiConfig dirty{};
  dirty.appearanceMode = AppearanceMode::Dark;
  dirty.dayBrightness = 666;
  dirty.screenOffEnabled = true;
  dirty.screenOffStartMinutes = 500;
  dirty.screenOffEndMinutes = 500;
  sanitizeUiConfig(dirty);
  if (dirty.screenOffEnabled || dirty.screenOffStartMinutes != 1380U || dirty.screenOffEndMinutes != 420U) return false;
  if (dirty.appearanceMode != AppearanceMode::Dark || dirty.dayBrightness != 666U) return false;
  return true;
}
static_assert(checkPackUnpackAndSanitize(), "off_sched pack/unpack and sanitize invariants");
'''
    res = subprocess.run(
        [str(compiler), '-std=c++14', '-x', 'c++', '-Iinclude', '-fsyntax-only', '-'],
        input=probe,
        text=True,
        encoding='utf-8',
        capture_output=True,
        cwd=FIRMWARE_DIR,
    )
    assert res.returncode == 0, f'固件 ui_schedule.h 编译期校验失败：\n{res.stderr}'


def test_firmware_storage_and_server_invariants() -> None:
    """检查 NVS 单键写入校验、保存失败不改内存、接口容量与 1000 行拆分约束。"""
    store = (FIRMWARE_DIR / 'src' / 'ui' / 'ui_config_store.cpp').read_text(encoding='utf-8')
    assert 'clock_v2_ui' in store
    assert '"off_sched"' in store, 'NVS 必须使用单键 off_sched 保存息屏调度'
    assert 'isKey("off_sched")' in store, '缺键升级必须先检查 isKey("off_sched") 以保持默认值'
    assert 'packScreenOffSchedule' in store and 'unpackScreenOffSchedule' in store
    # 保存必须校验写入返回值，并把 off_sched 放在最后写入
    save_body = store.split('bool UiConfigStore::save(', 1)[1]
    assert 'putUInt("off_sched"' in save_body or 'putULong("off_sched"' in save_body
    assert save_body.index('putBool("use_24h"') < save_body.index('"off_sched"'), 'off_sched 须在原有配置项之后最后写入'
    assert 'return false;' in save_body and 'ok' in save_body

    mgr = (FIRMWARE_DIR / 'src' / 'ui' / 'ui_manager.cpp').read_text(encoding='utf-8')
    update_body = mgr.split('bool UiManager::updateConfig(', 1)[1].split('\n}', 1)[0]
    assert 'if (!store_.save(sanitized))' in update_body, '保存失败不得改内存配置'
    assert update_body.index('store_.save(sanitized)') < update_body.index('config_ = sanitized;'), '须在保存成功后才更新内存配置'
    runtime_body = mgr.split('UiRuntimeState UiManager::runtime()', 1)[1].split('\n}', 1)[0]
    assert 'state.screenOff = isScreenOffActive(' in runtime_body
    assert 'renderer_.render(' in mgr.split('void UiManager::tick(', 1)[1].split('\n}', 1)[0]

    server_main = (FIRMWARE_DIR / 'src' / 'web_server.cpp').read_text(encoding='utf-8')
    server_ui_path = FIRMWARE_DIR / 'src' / 'web_server_ui.cpp'
    assert len(server_main.splitlines()) <= 1000, f'web_server.cpp 超过 1000 行：{len(server_main.splitlines())}'
    assert server_ui_path.is_file(), 'UI 接口成员函数应拆至 firmware/src/web_server_ui.cpp'
    server_ui = server_ui_path.read_text(encoding='utf-8')
    assert len(server_ui.splitlines()) <= 1000, f'web_server_ui.cpp 超过 1000 行：{len(server_ui.splitlines())}'

    assert 'StaticJsonDocument<768>' in server_ui, 'POST /api/ui/config 解析容量须为 768 字节'
    assert 'JSON_OBJECT_SIZE(2) + JSON_OBJECT_SIZE(12) + JSON_OBJECT_SIZE(7)' in server_ui
    assert 'overflowed()' in server_ui
    assert 'invalid_screen_off_schedule' in server_ui
    assert 'ui_save_failed' in server_ui
    assert '500' in server_ui
    for field in ('"screenOffEnabled"', '"screenOffStartMinutes"', '"screenOffEndMinutes"', '"screenOff"'):
        assert field in server_ui, f'缺少字段 {field}'


def test_web_screen_off_suite() -> None:
    """运行前端 Node 可执行测试：纯函数边界、API 校验与 Vue 组件交互。"""
    subprocess.run(['node', '--test', 'tests/ui_screen_off.cjs'], cwd=ROOT, check=True)


def test_layout_geometry() -> None:
    tokens = json.loads((ROOT / 'design' / 'ui_tokens.json').read_text(encoding='utf-8'))
    canvas = tokens['canvas']
    rects = tokens['rects']
    w, h = canvas['width'], canvas['height']
    assert w == 480 and h == 320
    # 主视觉行水平无缝守恒
    assert rects['clockCard']['x'] + rects['clockCard']['w'] + canvas['gap'] == rects['weatherCard']['x']
    assert rects['weatherCard']['x'] + rects['weatherCard']['w'] + canvas['paddingX'] == w
    # 底部行水平守恒
    assert rects['indoorCard']['x'] + rects['indoorCard']['w'] + canvas['gap'] == rects['forecastCard']['x']
    assert rects['forecastCard']['x'] + rects['forecastCard']['w'] + canvas['paddingX'] == w
    # 纵向守恒与主次面积占比（主视觉应占 ~76%）
    assert rects['clockCard']['y'] + rects['clockCard']['h'] + canvas['gap'] == rects['indoorCard']['y']
    assert rects['indoorCard']['y'] + rects['indoorCard']['h'] + canvas['paddingBottom'] == h
    hero_area = (rects['clockCard']['w'] + rects['weatherCard']['w']) * rects['clockCard']['h']
    sub_area = (rects['indoorCard']['w'] + rects['forecastCard']['w']) * rects['indoorCard']['h']
    ratio = hero_area / (hero_area + sub_area)
    assert 0.72 <= ratio <= 0.80, f'主视觉占比异常：{ratio:.3f}'
    print(f'PASS: schedule rules & 480x320 geometry (hero={ratio * 100:.1f}%, secondary={(1 - ratio) * 100:.1f}%)')


def period_label(hour: int) -> str:
    h = hour % 24
    if h < 5:
        return '凌晨'
    if h < 11:
        return '上午'
    if h < 13:
        return '中午'
    if h < 18:
        return '下午'
    return '晚上'


def test_period_labels() -> None:
    expected = {
        0: '凌晨', 4: '凌晨',
        5: '上午', 10: '上午',
        11: '中午', 12: '中午',
        13: '下午', 14: '下午', 17: '下午',
        18: '晚上', 23: '晚上',
    }
    for h, label in expected.items():
        assert period_label(h) == label, f'小时 {h} 时段错误'


if __name__ == '__main__':
    test_firmware_schedule_cpp_constexpr()
    test_firmware_storage_and_server_invariants()
    test_web_screen_off_suite()
    test_period_labels()
    test_layout_geometry()

    # 让既有 UI 入口同时检查编译产物，避免只测主题尺寸而漏掉局刷边界。
    import unittest
    from display_regression import DisplayRegression
    unittest.main()

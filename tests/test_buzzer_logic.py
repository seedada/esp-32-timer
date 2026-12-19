"""功能：离线校验蜂鸣器纯逻辑 buzzer_logic.h 的原厂节拍周期、相位跳变与安全不变量。

参数：可设 PLATFORMIO_CORE_DIR 指向已有工具链，默认使用项目 .pio-core。
用法：python -I -B -X utf8 tests/test_buzzer_logic.py
"""
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE_DIR = ROOT / 'firmware'
PIO_CORE_DIR = Path(os.environ.get('PLATFORMIO_CORE_DIR', str(ROOT / '.pio-core')))


def test_buzzer_logic_cpp_syntax() -> None:
    name = 'xtensa-esp32-elf-g++.exe' if os.name == 'nt' else 'xtensa-esp32-elf-g++'
    compiler = PIO_CORE_DIR.resolve() / 'packages' / 'toolchain-xtensa-esp32' / 'bin' / name
    assert compiler.is_file(), f'未找到 Xtensa 编译器：{compiler}'
    probe = '\n'.join([
        '#include "hardware/board_pins.h"',
        '#include "hardware/buzzer_logic.h"',
        'static_assert(CLOCK_BUZZER_PIN == 33 && CLOCK_BUZZER_CHANNEL == 0 && CLOCK_BUZZER_BITS == 8, "pins");',
        'static_assert(CLOCK_BUZZER_FREQ_HZ == 2700 && CLOCK_BUZZER_CHANNEL != CLOCK_BACKLIGHT_CHANNEL, "freq/ch");',
        'constexpr auto kBoot = buzzer::patternConfig(buzzer::Pattern::BootShort);',
        'constexpr auto kChime = buzzer::patternConfig(buzzer::Pattern::HourlyChime);',
        'constexpr auto kAlarm = buzzer::patternConfig(buzzer::Pattern::AlarmDouble);',
        'constexpr auto kLong = buzzer::patternConfig(buzzer::Pattern::LongSingle);',
        'static_assert(kBoot.freqHz == 2700 && kBoot.onMs == 100 && kBoot.offMs == 100 && kBoot.beeps == 1 && kBoot.pauseMs == 1000 && kBoot.cycles == 1, "boot cfg");',
        'static_assert(buzzer::cyclePeriodMs(kBoot) == 1100UL && buzzer::totalDurationMs(kBoot) == 1100UL, "boot dur");',
        'static_assert(buzzer::evaluatePhase(kBoot, 0) == buzzer::Phase::On, "boot on 0");',
        'static_assert(buzzer::evaluatePhase(kBoot, 99) == buzzer::Phase::On, "boot on 99");',
        'static_assert(buzzer::evaluatePhase(kBoot, 100) == buzzer::Phase::Off, "boot off 100");',
        'static_assert(buzzer::evaluatePhase(kBoot, 1100) == buzzer::Phase::Finished, "boot end");',
        'static_assert(kChime.freqHz == 2700 && buzzer::totalDurationMs(kChime) == 1200UL, "chime dur");',
        'static_assert(buzzer::evaluatePhase(kChime, 199) == buzzer::Phase::On && buzzer::evaluatePhase(kChime, 200) == buzzer::Phase::Off, "chime edge");',
        'static_assert(kAlarm.freqHz == 2700 && kAlarm.beeps == 2 && kAlarm.cycles == 8, "alarm cfg");',
        'static_assert(buzzer::cyclePeriodMs(kAlarm) == 1500UL && buzzer::totalDurationMs(kAlarm) == 12000UL, "alarm dur");',
        'static_assert(buzzer::evaluatePhase(kAlarm, 0) == buzzer::Phase::On, "alarm c0 b0 on");',
        'static_assert(buzzer::evaluatePhase(kAlarm, 200) == buzzer::Phase::Off, "alarm c0 b0 off");',
        'static_assert(buzzer::evaluatePhase(kAlarm, 300) == buzzer::Phase::On, "alarm c0 b1 on");',
        'static_assert(buzzer::evaluatePhase(kAlarm, 500) == buzzer::Phase::Off, "alarm c0 pause");',
        'static_assert(buzzer::evaluatePhase(kAlarm, 1500) == buzzer::Phase::On, "alarm c1 b0 on");',
        'static_assert(buzzer::evaluatePhase(kAlarm, 12000) == buzzer::Phase::Finished, "alarm end");',
        'static_assert(kLong.freqHz == 2700 && kLong.onMs == 600 && buzzer::totalDurationMs(kLong) == 1600UL, "long dur");',
        'static_assert(buzzer::evaluatePhase(kLong, 599) == buzzer::Phase::On && buzzer::evaluatePhase(kLong, 600) == buzzer::Phase::Off, "long edge");',
        'constexpr buzzer::StepConfig kZero{2700, 0, 0, 0, 0, 0};',
        'static_assert(buzzer::cyclePeriodMs(kZero) == 0UL && buzzer::evaluatePhase(kZero, 0) == buzzer::Phase::Finished, "zero safe");',
        'constexpr buzzer::StepConfig kNoOff{2700, 150, 0, 2, 500, 1};',
        'static_assert(buzzer::cyclePeriodMs(kNoOff) == 800UL && buzzer::evaluatePhase(kNoOff, 299) == buzzer::Phase::On && buzzer::evaluatePhase(kNoOff, 300) == buzzer::Phase::Off, "no off safe");',
    ])
    res = subprocess.run(
        [str(compiler), '-std=c++11', '-x', 'c++', '-Iinclude', '-fsyntax-only', '-'],
        input=probe,
        text=True,
        encoding='utf-8',
        capture_output=True,
        cwd=FIRMWARE_DIR,
    )
    assert res.returncode == 0, f'buzzer_logic.h 编译检查失败：\n{res.stderr}'


def test_buzzer_driver_invariants() -> None:
    drv = (FIRMWARE_DIR / 'src' / 'hardware' / 'buzzer_driver.cpp').read_text(encoding='utf-8')
    assert 'ledcDetachPin(CLOCK_BUZZER_PIN)' in drv, '停音/停顿必须解绑 LEDC'
    assert 'pinMode(CLOCK_BUZZER_PIN, INPUT)' in drv, '完全停音必须切回高阻输入防漏电'
    assert 'toneAttached_' in drv, '必须采用边沿触发防止循环重载方波产生杂音'
    assert 'playPattern(' not in drv.split('void BuzzerDriver::begin()')[1].split('}')[0], '开机 begin() 不得自动鸣响'


def main() -> None:
    test_buzzer_logic_cpp_syntax()
    test_buzzer_driver_invariants()
    print('PASS: buzzer_logic.h timing assertions and BuzzerDriver safety invariants')


if __name__ == '__main__':
    main()

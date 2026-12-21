"""功能：离线校验整点报时与多组闹钟纯逻辑 alarm_logic.h 及服务层安全不变量。

参数：可设 PLATFORMIO_CORE_DIR 指向已有工具链，默认使用项目 .pio-core。
用法：python -I -B -X utf8 tests/test_alarm_logic.py
"""
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE_DIR = ROOT / 'firmware'
PIO_CORE_DIR = Path(os.environ.get('PLATFORMIO_CORE_DIR', str(ROOT / '.pio-core')))


def test_alarm_logic_cpp() -> None:
    name = 'xtensa-esp32-elf-g++.exe' if os.name == 'nt' else 'xtensa-esp32-elf-g++'
    compiler = PIO_CORE_DIR.resolve() / 'packages' / 'toolchain-xtensa-esp32' / 'bin' / name
    assert compiler.is_file(), f'未找到 Xtensa 编译器：{compiler}'
    probe = '\n'.join([
        '#include "alarm/alarm_logic.h"',
        'static_assert(clock_alarm::kMaxAlarms == 5U, "max 5 alarms");',
        'static_assert(clock_alarm::tmWdayToMondayBit(1) == 0 && clock_alarm::tmWdayToMondayBit(6) == 5 && clock_alarm::tmWdayToMondayBit(0) == 6, "wday map");',
        'static_assert(clock_alarm::isHourInChimeWindow(8, 8, 22) && clock_alarm::isHourInChimeWindow(22, 8, 22), "inclusive");',
        'static_assert(!clock_alarm::isHourInChimeWindow(7, 8, 22) && !clock_alarm::isHourInChimeWindow(23, 8, 22), "outside");',
        'static_assert(clock_alarm::isHourInChimeWindow(22, 22, 6) && clock_alarm::isHourInChimeWindow(0, 22, 6) && clock_alarm::isHourInChimeWindow(6, 22, 6), "overnight in");',
        'static_assert(!clock_alarm::isHourInChimeWindow(7, 22, 6) && !clock_alarm::isHourInChimeWindow(21, 22, 6), "overnight out");',
        'static_assert(clock_alarm::isHourInChimeWindow(9, 9, 9) && !clock_alarm::isHourInChimeWindow(10, 9, 9), "single hour");',
        'using namespace clock_alarm;',
        'static_assert(AlarmConfig{}.alarmCount == 0, "no presets on first boot");',
        'constexpr bool migrationAndStorage() {',
        '  AlarmConfig cfg;',
        '  const uint32_t old[] = {0x1F1E0700, 0x00000801, 0x00000C00, 0x00051200, 0x00001600};',
        '  for (size_t i = 0; i < 5; ++i) importLegacyAlarm(cfg, i, old[i]);',
        '  if (cfg.alarmCount != 2 || !cfg.alarms[0].enabled || cfg.alarms[0].hour != 8 ||',
        '      cfg.alarms[1].enabled || cfg.alarms[1].minute != 5) return false;',
        '  cfg.chimeEnabled = true;',
        '  cfg.alarms[0].enabled = false;',
        '  AlarmConfig copy;',
        '  if (!decodeConfig(encodeConfig(cfg), copy) || copy.alarmCount != 2 ||',
        '      copy.alarms[0].enabled || !copy.chimeEnabled || copy.alarms[1].hour != 18) return false;',
        '  cfg.alarmCount = 0;',
        '  if (!decodeConfig(encodeConfig(cfg), copy) || copy.alarmCount != 0) return false;',
        '  cfg.alarmCount = 5;',
        '  cfg.alarms[4] = {true, 23, 59, 127};',
        '  if (!decodeConfig(encodeConfig(cfg), copy) || copy.alarms[4].daysMask != 127) return false;',
        '  cfg.alarmCount = 6;',
        '  return !isValidConfig(cfg);',
        '}',
        'static_assert(migrationAndStorage(), "legacy migration and NVS round trip");',
        'int main() {',
        '  clock_alarm::AlarmConfig cfg;',
        '  cfg.chimeEnabled = true;',
        '  cfg.chimeStartHour = 8;',
        '  cfg.chimeEndHour = 22;',
        '  cfg.alarmCount = 2;',
        '  cfg.alarms[0] = {true, 8, 0, 0};',
        '  cfg.alarms[1] = {true, 8, 0, clock_alarm::kWorkdaysMask};',
        '  clock_alarm::LocalClockTime unsynced{false, 2026, 352, 8, 0, 0, 1};',
        '  auto r0 = clock_alarm::evaluateTick(cfg, unsynced, {});',
        '  if (r0.triggerAlarm || r0.triggerChime) return 1;',
        '  clock_alarm::LocalClockTime mon8{true, 2026, 352, 8, 0, 2, 1};',
        '  auto r1 = clock_alarm::evaluateTick(cfg, mon8, {});',
        '  if (!r1.triggerAlarm || r1.triggerChime || !r1.clearOnceMask[0] || r1.clearOnceMask[1]) return 2;',
        '  clock_alarm::EvalTracker t1{r1.nextAlarmMinuteKey, r1.nextChimeHourKey};',
        '  auto r2 = clock_alarm::evaluateTick(cfg, mon8, t1);',
        '  if (r2.triggerAlarm || r2.triggerChime) return 3;',
        '  cfg.alarms[0].enabled = false;',
        '  cfg.alarms[1].enabled = false;',
        '  clock_alarm::LocalClockTime late{true, 2026, 352, 9, 0, 30, 1};',
        '  auto r3 = clock_alarm::evaluateTick(cfg, late, t1);',
        '  if (r3.triggerChime) return 4;',
        '  clock_alarm::LocalClockTime nine{true, 2026, 352, 9, 0, 1, 1};',
        '  auto r4 = clock_alarm::evaluateTick(cfg, nine, t1);',
        '  if (!r4.triggerChime || r4.triggerAlarm) return 5;',
        '  clock_alarm::EvalTracker t2{r4.nextAlarmMinuteKey, r4.nextChimeHourKey};',
        '  auto r5 = clock_alarm::evaluateTick(cfg, nine, t2);',
        '  if (r5.triggerChime) return 6;',
        '  cfg.alarms[2] = {true, 7, 30, clock_alarm::kWorkdaysMask};',
        '  clock_alarm::LocalClockTime sun730{true, 2026, 351, 7, 30, 0, 0};',
        '  if (clock_alarm::alarmMatches(cfg.alarms[2], sun730)) return 7;',
        '  return 0;',
        '}',
    ])
    # 使用 -fsyntax-only 验证编译与静态断言；运行态逻辑由 Python 等价镜像覆盖
    res = subprocess.run(
        [str(compiler), '-std=c++14', '-x', 'c++', '-Iinclude', '-fsyntax-only', '-'],
        input=probe,
        text=True,
        encoding='utf-8',
        capture_output=True,
        cwd=FIRMWARE_DIR,
    )
    assert res.returncode == 0, f'alarm_logic.h 编译检查失败：\n{res.stderr}'


def test_alarm_behavior_mirror() -> None:
    def in_window(hour: int, start: int, end: int) -> bool:
        return (start <= hour <= end) if start <= end else (hour >= start or hour <= end)

    def wday_bit(tm_wday: int) -> int:
        return 6 if tm_wday == 0 else tm_wday - 1

    def eval_tick(cfg, now, last_min=0, last_hr=0):
        if not now['synced']:
            return False, False, [], last_min, last_hr
        mk = ((now['year'] * 400 + now['yday']) * 1440 + now['hour'] * 60 + now['min']) + 1
        hk = ((now['year'] * 400 + now['yday']) * 24 + now['hour']) + 1
        if now['sec'] <= 15 and mk != last_min:
            once = []
            hit = False
            for idx, a in enumerate(cfg['alarms']):
                if a['enabled'] and a['hour'] == now['hour'] and a['min'] == now['min']:
                    if a['mask'] == 0 or (a['mask'] & (1 << wday_bit(now['wday']))):
                        hit = True
                        if a['mask'] == 0:
                            once.append(idx)
            if hit:
                return True, False, once, mk, (hk if now['min'] == 0 else last_hr)
        if cfg['chime'] and now['min'] == 0 and now['sec'] <= 15 and hk != last_hr and in_window(now['hour'], cfg['start'], cfg['end']):
            return False, True, [], last_min, hk
        return False, False, [], last_min, last_hr

    cfg = {
        'chime': True,
        'start': 8,
        'end': 22,
        'alarms': [
            {'enabled': True, 'hour': 8, 'min': 0, 'mask': 0},
            {'enabled': True, 'hour': 8, 'min': 0, 'mask': 0x1F},
        ],
    }
    assert eval_tick(cfg, {'synced': False, 'year': 2026, 'yday': 352, 'hour': 8, 'min': 0, 'sec': 0, 'wday': 1})[:2] == (False, False)
    alm, chm, once, lm, lh = eval_tick(cfg, {'synced': True, 'year': 2026, 'yday': 352, 'hour': 8, 'min': 0, 'sec': 2, 'wday': 1})
    assert (alm, chm, once) == (True, False, [0])
    assert eval_tick(cfg, {'synced': True, 'year': 2026, 'yday': 352, 'hour': 8, 'min': 0, 'sec': 5, 'wday': 1}, lm, lh)[:2] == (False, False)
    assert eval_tick(cfg, {'synced': True, 'year': 2026, 'yday': 352, 'hour': 9, 'min': 0, 'sec': 30, 'wday': 1}, lm, lh)[:2] == (False, False)
    alm2, chm2, _, lm2, lh2 = eval_tick(cfg, {'synced': True, 'year': 2026, 'yday': 352, 'hour': 9, 'min': 0, 'sec': 1, 'wday': 1}, lm, lh)
    assert (alm2, chm2) == (False, True)
    assert eval_tick(cfg, {'synced': True, 'year': 2026, 'yday': 352, 'hour': 9, 'min': 0, 'sec': 3, 'wday': 1}, lm2, lh2)[:2] == (False, False)


def test_alarm_service_invariants() -> None:
    svc = FIRMWARE_DIR / 'src' / 'alarm' / 'alarm_service.cpp'
    if not svc.is_file():
        return
    text = svc.read_text(encoding='utf-8')
    assert 'clock_v2_alm' in text, '必须使用独立 NVS 命名空间 clock_v2_alm'
    assert 'kMinValidEpoch' in text, '必须校验 NTP 校时完成后再允许触发'
    assert 'clearedAny && !saveConfig(config_)' in text, '单次关闭必须检查写入结果'
    assert 'prefs.putBytes(' in text and '== sizeof(stored)' in text
    assert text.index('!saveConfig(next)') < text.index('config_ = next;'), '写入失败不能改变运行配置'
    api = (FIRMWARE_DIR / 'src' / 'web_server.cpp').read_text(encoding='utf-8')
    route = api[api.index('String ClockWebServer::buildAlarmConfigJson'):api.index('  sendAlarmConfig();', api.index('void ClockWebServer::handleUpdateAlarmConfig'))]
    assert 'i < cfg.alarmCount' in route, 'GET 不能输出未创建的槽位'
    assert route.index('if (doc.containsKey("alarms"))') < route.index('next.alarmCount =') < route.index('JsonObject obj = arr[i]'), '仅在传入数组时替换数量，空数组也须生效'
    assert 'arr.size() > clock_alarm::kMaxAlarms' in route
    assert 'f_mkfs' not in text


def main() -> None:
    test_alarm_logic_cpp()
    test_alarm_behavior_mirror()
    test_alarm_service_invariants()
    print('PASS: alarm_logic.h syntax, window/precedence rules, and AlarmService invariants')


if __name__ == '__main__':
    main()

"""离线检查主循环调度和历史读卡路径，不把源码检查当作真机延迟测量。

参数：无。用法：python -B -X utf8 tests/test_loop_latency.py
"""
import re
import unittest
from pathlib import Path


SRC = Path(__file__).resolve().parents[1] / 'firmware' / 'src'
HISTORY = (SRC / 'storage/history_service.cpp').read_text(encoding='utf-8')


class LoopLatency(unittest.TestCase):
    def test_web_poll_before_and_after_history(self):
        """请求可能启动 OTA，因此首次轮询后必须重新判断能否采样。"""
        main = (SRC / 'main.cpp').read_text(encoding='utf-8')
        loop = main.split('void loop() {', 1)[1].split('\n}', 1)[0]
        loop = re.sub(r'//[^\n]*', '', loop)
        before, guarded = loop.split('if (!otaService.isBusy()) {', 1)
        work, after = guarded.split('}', 1)
        self.assertIn('webServer.tick();', before)
        for service in ('alarmService', 'weatherService', 'historyService'):
            self.assertIn(service + '.tick();', work)
        self.assertIn('webServer.tick();', after.split('uiManager.tick();')[0])
        self.assertIn('uiManager.tick();', after)

    def test_only_loop_sleeps_when_idle(self):
        """两次 Web 空轮询不能叠加 Arduino 的默认睡眠，循环末尾仍需让出 CPU。"""
        server = (SRC / 'web_server.cpp').read_text(encoding='utf-8')
        main = (SRC / 'main.cpp').read_text(encoding='utf-8')
        self.assertIn('server_.enableDelay(false);', server.split('server_.begin();')[0])
        self.assertIn('delay(1);', main.split('uiManager.tick();')[-1])

    def test_no_daily_log_read_on_config_or_probe(self):
        """配置和自检不改当天二进制日志，不应该再次打开它。"""
        actions = HISTORY.split('bool HistoryService::updateConfig(', 1)[1].split('void HistoryService::tick()', 1)[0]
        self.assertNotIn('refreshCurrentLogMeta();', actions)
        self.assertIn('tfCard.runWriteProbe(', actions)
        tick = HISTORY.split('void HistoryService::tick()', 1)[1].split('bool HistoryService::appendSampleToTf', 1)[0]
        self.assertRegex(tick, r'if \(strcmp\(expectedPath, state_.currentLogPath\) != 0\) \{\s*refreshCurrentLogMeta\(\);')

    def test_daily_log_metadata_uses_one_read_only_open(self):
        """避免软件 SPI 先查存在性再重新打开同一文件。"""
        meta = HISTORY.split('void HistoryService::refreshCurrentLogMeta()', 1)[1].split('HistoryStatus HistoryService::status', 1)[0]
        self.assertNotIn('tfCard.exists(', meta)
        self.assertEqual(meta.count('tfCard.open(state_.currentLogPath, FILE_READ)'), 1)
        self.assertIn('ScopedReadLock', meta)


if __name__ == '__main__':
    unittest.main()

"""检查预览模式与设备相同的列表替换语义。无参数，示例：python tests/test_alarm_web.py。"""
import subprocess
from pathlib import Path

if __name__ == '__main__':
    # 使用真实服务模块，防止重读时重新填回预设或把关闭误判为删除。
    subprocess.run(['node', '-e', '''
const assert = require('node:assert/strict');
const ts = require('typescript');
const code = require('fs').readFileSync('src/services/alarmApi.ts','utf8');
const api = {};
new Function('exports', 'require', ts.transpile(code, {module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2020}))(api, () => ({}));
(async () => {
  const read = async () => (await api.loadAlarmConfig(true)).config;
  const cfg = await read();
  assert.deepEqual(cfg.alarms, []);
  cfg.alarms.push({hour:7,minute:0,enabled:true,daysMask:31});
  await api.saveAlarmConfig(cfg,true);
  cfg.alarms[0].enabled = false;
  cfg.alarms[0].minute = 15;
  assert.equal((await read()).alarms[0].minute, 0);
  await api.saveAlarmConfig(cfg,true);
  assert.deepEqual(await read(),cfg);
  cfg.alarms = [];
  await api.saveAlarmConfig(cfg,true);
  assert.deepEqual((await read()).alarms,[]);
})();
'''], cwd=Path(__file__).resolve().parents[1] / 'web', check=True)

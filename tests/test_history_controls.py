"""离线验证设备页与趋势图。无参数，示例：python -X utf8 tests/test_history_controls.py。"""
from pathlib import Path
import subprocess


def test_history_controls():
    subprocess.run(['node', 'history_controls.cjs'], cwd=Path(__file__).parent, check=True)


if __name__ == '__main__':
    test_history_controls()

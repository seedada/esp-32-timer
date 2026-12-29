"""离线运行历史页组件测试。无参数，示例：python -B -X utf8 tests/test_history_view.py。"""
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def test_history_view() -> None:
    """沿用网页已有的编译器，不启动开发代理，也不生成构建产物。"""
    subprocess.run(['node', 'tests/history_view.cjs'], cwd=ROOT, check=True)


if __name__ == '__main__':
    test_history_view()

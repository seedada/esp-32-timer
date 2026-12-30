#pragma once
#include <ff.h>

namespace storage {
/** 当前 SDK 每个 FIL 内含 4096 字节缓存，不能挤占 8192 字节主循环栈。
 * 无参数；仅在 TF 读锁或受控写窗口内使用，例如 FIL& file = historyFile()。
 * 每次成功打开后须在解锁前关闭，禁止在持有句柄时嵌套另一笔文件操作。 */
inline FIL& historyFile() {
  static FIL file;
  return file;
}
}  // namespace storage

#pragma once
#include <stddef.h>
#include <stdint.h>

namespace net {

/**
 * 功能：极简零依赖 QR 码编码器（ISO/IEC 18004 Byte 模式、ECC L、版本 1–4，最大 78 字节）。
 * 原因：所有矩阵均按 1 bit/module 压缩（137 字节），避免在 ESP32 默认 8KB loopTask 栈上溢出。
 */
class QrMatrix {
 public:
  static constexpr uint8_t kMaxSize = 33;
  static constexpr size_t kGridBytes = (kMaxSize * kMaxSize + 7) / 8;

  bool encode(const char* text);
  uint8_t size() const { return size_; }
  bool isDark(uint8_t x, uint8_t y) const;

 private:
  uint8_t size_ = 0;
  uint8_t modules_[kGridBytes] = {0};
};

}  // namespace net

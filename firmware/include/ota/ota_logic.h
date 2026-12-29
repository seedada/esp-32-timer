#pragma once
#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ota {

// 最小有效固件 64 KiB，最大不超过单应用槽位 4 MiB
constexpr uint32_t kMinFirmwareBytes = 65536UL;
constexpr uint32_t kMaxFirmwareBytes = 4194304UL;
// 开机试运行稳定 15 秒且屏幕就绪后自动确认保留，避免正常升级还需人工反复点击
constexpr uint32_t kAutoConfirmDelayMs = 15000UL;
// HTTP 响应先落回浏览器再触发重启，防止手机端误报断连失败
constexpr uint32_t kRebootDelayMs = 1500UL;
constexpr uint32_t kChunkBytes = 16UL * 1024;
enum class ChunkAction { Reject, Write, Ack };

/** written 为设备已接收字节，offset、length 为本片范围，total 为镜像大小。
 * 例如首片应答丢失后重发 offset=0，只返回 16384 的确认位置，不再写 Flash。
 * 变速时偏移只能按最小单位对齐；只有尾片允许非整档长度。
 */
constexpr ChunkAction chunkAction(uint32_t written, uint32_t offset, uint32_t length, uint32_t total) {
  return offset >= total || offset % 512 || written > total || !length ||
         length > kChunkBytes || length > total - offset ||
         (length != total - offset && (length < 512 || (length & (length - 1))))
             ? ChunkAction::Reject
             : offset == written ? ChunkAction::Write
             : offset + length == written ? ChunkAction::Ack : ChunkAction::Reject;
}

/** now 和 last 均取 millis()，例如跨计数回绕后仍按实际空闲时长释放会话。 */
constexpr bool sessionExpired(uint32_t now, uint32_t last) {
  return static_cast<uint32_t>(now - last) >= 180000UL;
}

/**
 * 功能：校验待升级文件大小是否落在 ESP32 应用分区合法范围内。
 * 参数：size 字节数；slotLimit 目标 OTA 分区容量（字节）。
 */
inline bool isValidFirmwareSize(uint32_t size, uint32_t slotLimit) {
  uint32_t cap = (slotLimit > 0 && slotLimit < kMaxFirmwareBytes) ? slotLimit : kMaxFirmwareBytes;
  return size >= kMinFirmwareBytes && size <= cap;
}

/**
 * 功能：校验 ESP32 应用镜像前 24 字节头部，提前拦截误传的 CSV、ZIP 或其他芯片固件。
 * 参数：header 指向首包至少 24 字节数据；len 当前可用字节数；errorOut 失败原因。
 */
inline bool validateEsp32ImageHeader(const uint8_t* header, size_t len, const char*& errorOut) {
  if (!header || len < 24) {
    errorOut = "首包数据不足 24 字节";
    return false;
  }
  if (header[0] != 0xE9) {
    errorOut = "不是有效的 ESP32 固件镜像（魔数非 0xE9）";
    return false;
  }
  uint8_t segments = header[1];
  if (segments == 0 || segments > 16) {
    errorOut = "镜像段数量异常";
    return false;
  }
  // 小端偏移 12-13 为芯片 ID：0 = 原始 ESP32（排除 S2/S3/C3 误刷）
  uint16_t chipId = uint16_t(header[12]) | (uint16_t(header[13]) << 8);
  if (chipId != 0) {
    errorOut = "固件芯片型号不匹配（非原始 ESP32）";
    return false;
  }
  errorOut = nullptr;
  return true;
}

/**
 * 功能：校验并规范化 32 位十六进制 MD5 为小写字符串。
 * 原因：ESP32 Arduino Updater.cpp 使用小写 hex 与 _target_md5 做字符串全等比对。
 */
inline bool normalizeMd5Hex(const char* raw, char out[33]) {
  if (!raw || !out) {
    return false;
  }
  if (strlen(raw) != 32) {
    return false;
  }
  for (size_t i = 0; i < 32; ++i) {
    unsigned char ch = static_cast<unsigned char>(raw[i]);
    if (!isxdigit(ch)) {
      return false;
    }
    out[i] = static_cast<char>(tolower(ch));
  }
  out[32] = '\0';
  return true;
}

}  // namespace ota

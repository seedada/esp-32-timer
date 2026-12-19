#pragma once
#include <stdint.h>

namespace net {

// 固件沿用 C++11；支持 C++14 的编译器可以在编译期验证带循环的列表操作。
#if __cpp_constexpr >= 201304L
#define WIFI_CONSTEXPR constexpr
#else
#define WIFI_CONSTEXPR
#endif

/**
 * 整表作为一个 NVS blob 写入，不能放指针或 String。字段布局变化时须更换版本。
 * ssid 和 password 是以零结尾的字节串；keep 仅复用同名记录的密码。
 * 示例：先在副本上执行 next.upsert("Guest", "", false)，提交成功后再替换原表。
 */
struct WifiProfiles {
  static constexpr uint8_t kCapacity = 5;
  struct Entry {
    char ssid[33];
    char password[64];
  };
  uint8_t version = 1;
  uint8_t count = 0;
  uint8_t preferred = 0;
  Entry entries[kCapacity] = {};

  WIFI_CONSTEXPR int find(const char* ssid) const {
    for (uint8_t i = 0; i < count; ++i) {
      unsigned j = 0;
      while (ssid[j] && ssid[j] == entries[i].ssid[j]) ++j;
      if (ssid[j] == entries[i].ssid[j]) return i;
    }
    return -1;
  }

  WIFI_CONSTEXPR bool valid() const {
    if (version != 1 || count > kCapacity || (count ? preferred >= count : preferred != 0)) return false;
    for (uint8_t i = 0; i < count; ++i) {
      const Entry& e = entries[i];
      if (!e.ssid[0] || e.ssid[32] || e.password[63] || find(e.ssid) != i) return false;
      if (e.password[0]) {
        for (unsigned j = 1; j < 8; ++j) if (!e.password[j]) return false;
      }
    }
    return true;
  }

  WIFI_CONSTEXPR bool upsert(const char* ssid, const char* password, bool keep) {
    if (!ssid[0]) return false;
    int i = find(ssid);
    if (i >= 0 && keep) return true;
    if (i < 0 && count == kCapacity) return false;
    Entry entry{};
    for (unsigned j = 0; ssid[j]; ++j) {
      if (j == 32) return false;
      entry.ssid[j] = ssid[j];
    }
    unsigned n = 0;
    while (password[n]) {
      if (n == 63) return false;
      entry.password[n] = password[n];
      ++n;
    }
    if (n && n < 8) return false;
    if (i < 0) i = count++;
    entries[i] = entry;
    return true;
  }

  // i 来自 find 的有效结果；删除非首选项时，首选项需跟随记录一起移动。
  WIFI_CONSTEXPR void erase(uint8_t i) {
    if (i >= count) return;
    if (preferred == i) preferred = 0;
    else if (preferred > i) --preferred;
    for (; i + 1 < count; ++i) entries[i] = entries[i + 1];
    entries[--count] = Entry{};
  }

  constexpr uint8_t next(uint8_t i) const { return i + 1 < count ? i + 1 : 0; }
};
#undef WIFI_CONSTEXPR
}  // namespace net

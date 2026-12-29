#pragma once
#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace storage {

// 每次请求限制软件 SPI 读取量，避免连续扫描整个月文件阻塞主循环。
constexpr uint32_t kHistoryChunkBytes = 32768UL;
// 单份日志达到 1 MiB 后停止追加，防止占满 TF 卡
constexpr uint32_t kHistoryMaxFileBytes = 1048576UL;
// 软件 SPI 实测读速偏慢，图表预览只读首行表头与末尾 64 KiB 窗口，保护主循环与屏幕响应
constexpr uint32_t kHistoryPreviewTailBytes = 65536UL;
constexpr size_t kHistoryMaxPreviewRows = 200U;
constexpr size_t kHistoryMaxListedFiles = 40U;
constexpr size_t kHistoryRamCapacity = 144U;
constexpr uint32_t kHistoryDefaultIntervalSec = 600U;
constexpr uint32_t kHistoryMinIntervalSec = 60U;
constexpr uint32_t kHistoryMaxIntervalSec = 86400U;

constexpr const char* kHistoryDirPath = "/clock_v2";
constexpr const char* kHistoryProbePath = "/clock_v2/_write_probe.tmp";
constexpr const char* kHistoryProbePayload = "CLOCK_V2_PROBE_OK:2026\n";
constexpr const char* kHistoryCsvHeader = "time,indoor_c,indoor_hum,outdoor_c,outdoor_hum,pressure_kpa,weather";

/**
 * 功能：按固定文件名匹配分块请求，避免为查询历史开放任意 CSV。模板中的 # 仅匹配一位数字。
 * 参数：path 是相对路径，pattern 是固件内置模板；递归深度受模板长度限制。
 * 用法：isHistoryChunkPath("clock_v2/day_20261222.csv")，不需要先枚举目录。
 */
constexpr bool matchesHistoryName(const char* path, const char* pattern) {
  return !*pattern ? !*path :
      (*pattern == '#' ? (*path >= '0' && *path <= '9') : *path == *pattern) &&
      matchesHistoryName(path + 1, pattern + 1);
}

constexpr bool isHistoryChunkPath(const char* path) {
  return matchesHistoryName(path, "clock_v2/day_########.csv") ||
         matchesHistoryName(path, "clock_v2/log_######.csv") ||
         matchesHistoryName(path, "t.csv") || matchesHistoryName(path, "w.csv") ||
         matchesHistoryName(path, "2025v.csv");
}

/**
 * 功能：限制每条内存采样占用，缺测值用 NAN 区别于有效的 0% 湿度。
 * 参数：epoch 为 UTC 秒时间戳，indoorHum 为室内相对湿度百分比。
 * 用法：HistorySample s; s.epoch = now; s.indoorHum = 52.5f;
 */
struct HistorySample {
  uint32_t epoch = 0;
  float indoorC = NAN;
  float indoorHum = NAN;
  float pressureKpa = NAN;
  float outdoorC = NAN;
  float outdoorHum = NAN;
};

static_assert(sizeof(HistorySample) == 24, "HistorySample must stay compact at 24 bytes");

/**
 * 功能：定长环形历史缓冲，保留最近 Capacity 条有效采样供开机后秒开趋势曲线。
 * 参数：Capacity 模板参数指定最大条数（默认 144 条约 3.4 KiB）。
 * 用法：HistoryRingBuffer<144> ring; ring.push(sample); const HistorySample& s = ring.at(0);
 */
template <size_t Capacity>
class HistoryRingBuffer {
 public:
  void clear() {
    head_ = 0;
    count_ = 0;
  }

  void push(const HistorySample& sample) {
    items_[head_] = sample;
    head_ = (head_ + 1U) % Capacity;
    if (count_ < Capacity) {
      ++count_;
    }
  }

  size_t size() const { return count_; }

  // idx=0 表示当前最旧一条，idx=size()-1 表示最新一条
  const HistorySample& at(size_t idx) const {
    size_t start = (head_ + Capacity - count_) % Capacity;
    return items_[(start + idx) % Capacity];
  }

 private:
  HistorySample items_[Capacity]{};
  size_t head_ = 0;
  size_t count_ = 0;
};

inline bool asciiEqualIgnoreCase(const char* a, const char* b, size_t len) {
  for (size_t i = 0; i < len; ++i) {
    if (tolower(static_cast<unsigned char>(a[i])) != tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

inline bool hasCsvExtension(const char* name) {
  if (!name) return false;
  size_t len = strlen(name);
  return len >= 5 && asciiEqualIgnoreCase(name + len - 4, ".csv", 4);
}

inline bool isSafeFileNameSegment(const char* seg) {
  if (!seg || seg[0] == '\0' || seg[0] == '.') {
    return false;
  }
  if (strstr(seg, "..") != nullptr) {
    return false;
  }
  if (asciiEqualIgnoreCase(seg, "System Volume Information", strlen("System Volume Information"))) {
    return false;
  }
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(seg); *p; ++p) {
    // 屏蔽路径分隔符、驱动器冒号及控制字符，防止绕过目录白名单
    if (*p < 0x20 || *p == 0x7F || *p == '/' || *p == '\\' || *p == ':' || *p == '*' || *p == '?' ||
        *p == '"' || *p == '<' || *p == '>' || *p == '|') {
      return false;
    }
  }
  return true;
}

/**
 * 功能：严格校验历史 CSV 浏览/下载请求路径，仅允许根目录单层 *.csv 或 clock_v2/*.csv。
 * 参数：raw 前端传入的相对路径；out 输出带前导 '/' 的规范绝对路径；isV2 标记是否属于本机新日志目录。
 * 用法：if (validateHistoryCsvPath(arg.c_str(), absPath, sizeof(absPath), isV2)) { ... }
 */
inline bool validateHistoryCsvPath(const char* raw, char* out, size_t outCap, bool& isV2) {
  isV2 = false;
  if (!raw || !out || outCap < 8 || raw[0] == '\0' || raw[0] == '/') {
    return false;
  }
  size_t rawLen = strlen(raw);
  if (rawLen > 96 || strchr(raw, '\\') != nullptr) {
    return false;
  }

  const char* slash = strchr(raw, '/');
  const char* baseName = raw;
  if (slash != nullptr) {
    size_t prefixLen = static_cast<size_t>(slash - raw);
    // 只放行 clock_v2 这一层受控子目录，拒绝任意多层路径
    if (prefixLen != 8 || strncmp(raw, "clock_v2", 8) != 0) {
      return false;
    }
    baseName = slash + 1;
    if (strchr(baseName, '/') != nullptr) {
      return false;
    }
    isV2 = true;
  }

  if (!isSafeFileNameSegment(baseName) || !hasCsvExtension(baseName)) {
    return false;
  }
  size_t needed = 1 + rawLen + 1;
  if (needed > outCap) {
    return false;
  }
  out[0] = '/';
  memcpy(out + 1, raw, rawLen + 1);
  return true;
}

/**
 * 功能：校验日期筛选参数，只允许空串或严格的 8 位 YYYYMMDD 数字。
 * 参数：value 查询参数字符串指针（可为空）。
 * 用法：if (!isValidDateParam(begin.c_str())) return 400;
 */
inline bool isValidDateParam(const char* value) {
  if (!value || value[0] == '\0') {
    return true;
  }
  if (strlen(value) != 8) {
    return false;
  }
  for (size_t i = 0; i < 8; ++i) {
    if (!isdigit(static_cast<unsigned char>(value[i]))) {
      return false;
    }
  }
  int month = (value[4] - '0') * 10 + (value[5] - '0');
  int day = (value[6] - '0') * 10 + (value[7] - '0');
  return month >= 1 && month <= 12 && day >= 1 && day <= 31;
}

/**
 * 功能：清洗写入 CSV 文本列的天气描述，防止逗号、引号或换行破坏列结构。
 * 参数：in 输入字符串；out 输出缓冲区；outCap 输出容量。
 * 用法：sanitizeCsvTextField(ws.description, safeDesc, sizeof(safeDesc));
 */
inline void sanitizeCsvTextField(const char* in, char* out, size_t outCap) {
  if (!out || outCap == 0) {
    return;
  }
  if (!in) {
    out[0] = '\0';
    return;
  }
  size_t j = 0;
  for (size_t i = 0; in[i] != '\0' && j + 1 < outCap; ++i) {
    unsigned char ch = static_cast<unsigned char>(in[i]);
    if (ch == ',' || ch == '\r' || ch == '\n' || ch == '"') {
      out[j++] = ' ';
    } else if (ch >= 0x20) {
      out[j++] = static_cast<char>(ch);
    }
  }
  out[j] = '\0';
}

/**
 * 功能：尝试从 CSV 数据行开头提取 YYYYMMDD 日期，供日期范围筛选复用。
 * 参数：line 原始行文本；out 输出 8 位日期 + '\0'。
 * 用法：char day[9]; if (extractRowDateDigits(line, day)) { ... }
 */
inline bool extractRowDateDigits(const char* line, char out[9]) {
  if (!line) {
    return false;
  }
  // 跳过可能存在的 UTF-8 BOM 或前导空白
  const unsigned char* p = reinterpret_cast<const unsigned char*>(line);
  if (p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) {
    p += 3;
  }
  while (*p == ' ' || *p == '\t' || *p == '"') {
    ++p;
  }
  const char* s = reinterpret_cast<const char*>(p);
  size_t len = strlen(s);
  if (len >= 10 && isdigit(static_cast<unsigned char>(s[0])) &&
      isdigit(static_cast<unsigned char>(s[1])) && isdigit(static_cast<unsigned char>(s[2])) &&
      isdigit(static_cast<unsigned char>(s[3])) && (s[4] == '-' || s[4] == '/') &&
      isdigit(static_cast<unsigned char>(s[5])) && isdigit(static_cast<unsigned char>(s[6])) &&
      (s[7] == '-' || s[7] == '/') && isdigit(static_cast<unsigned char>(s[8])) &&
      isdigit(static_cast<unsigned char>(s[9]))) {
    out[0] = s[0];
    out[1] = s[1];
    out[2] = s[2];
    out[3] = s[3];
    out[4] = s[5];
    out[5] = s[6];
    out[6] = s[8];
    out[7] = s[9];
    out[8] = '\0';
    return isValidDateParam(out);
  }
  if (len >= 8) {
    for (size_t i = 0; i < 8; ++i) {
      if (!isdigit(static_cast<unsigned char>(s[i]))) {
        return false;
      }
      out[i] = s[i];
    }
    out[8] = '\0';
    return isValidDateParam(out);
  }
  return false;
}

}  // namespace storage

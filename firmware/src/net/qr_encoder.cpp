#include "net/qr_encoder.h"
#include <string.h>

namespace net {

namespace {
struct VersionInfo {
  uint8_t version;
  uint8_t size;
  uint8_t dataBytes;
  uint8_t ecBytes;
  uint8_t alignCenter;
};

constexpr VersionInfo kVersions[] = {
    {1, 21, 19, 7, 0},
    {2, 25, 34, 10, 18},
    {3, 29, 55, 15, 22},
    {4, 33, 80, 20, 26},
};

inline bool getBit(const uint8_t* bits, size_t idx) {
  return (bits[idx >> 3] & static_cast<uint8_t>(1U << (idx & 7U))) != 0;
}

inline void putBit(uint8_t* bits, size_t idx, bool val) {
  if (val) {
    bits[idx >> 3] |= static_cast<uint8_t>(1U << (idx & 7U));
  } else {
    bits[idx >> 3] &= static_cast<uint8_t>(~(1U << (idx & 7U)));
  }
}

uint8_t gfMul(uint8_t a, uint8_t b) {
  uint8_t res = 0;
  for (int i = 0; i < 8; ++i) {
    if (b & 1) res ^= a;
    bool carry = (a & 0x80) != 0;
    a <<= 1;
    if (carry) a ^= 0x1D;
    b >>= 1;
  }
  return res;
}

void rsComputeDivisor(uint8_t degree, uint8_t* out) {
  memset(out, 0, degree);
  out[degree - 1] = 1;
  uint8_t root = 1;
  for (uint8_t i = 0; i < degree; ++i) {
    for (uint8_t j = 0; j < degree; ++j) {
      out[j] = gfMul(out[j], root);
      if (j + 1 < degree) out[j] ^= out[j + 1];
    }
    root = gfMul(root, 0x02);
  }
}

void rsComputeRemainder(const uint8_t* data, uint8_t dataLen, uint8_t ecLen, uint8_t* out) {
  uint8_t divisor[20];
  rsComputeDivisor(ecLen, divisor);
  memset(out, 0, ecLen);
  for (uint8_t i = 0; i < dataLen; ++i) {
    uint8_t factor = data[i] ^ out[0];
    memmove(out, out + 1, ecLen - 1);
    out[ecLen - 1] = 0;
    for (uint8_t j = 0; j < ecLen; ++j) {
      out[j] ^= gfMul(divisor[j], factor);
    }
  }
}

void appendBits(uint8_t* buf, size_t& bitLen, uint32_t val, uint8_t count) {
  for (int8_t i = count - 1; i >= 0; --i) {
    if ((val >> i) & 1U) {
      buf[bitLen >> 3] |= static_cast<uint8_t>(0x80U >> (bitLen & 7U));
    }
    ++bitLen;
  }
}

inline void setModule(uint8_t* grid, uint8_t* isFunc, uint8_t size, int x, int y, bool dark) {
  if (x < 0 || y < 0 || x >= size || y >= size) return;
  size_t idx = static_cast<size_t>(y) * size + x;
  putBit(grid, idx, dark);
  putBit(isFunc, idx, true);
}

void drawFinder(uint8_t* grid, uint8_t* isFunc, uint8_t size, int ox, int oy) {
  for (int dy = -1; dy <= 7; ++dy) {
    for (int dx = -1; dx <= 7; ++dx) {
      bool inBox = (dx >= 0 && dx <= 6 && dy >= 0 && dy <= 6);
      bool dark = false;
      if (inBox) {
        int dist = dx < dy ? dx : dy;
        int dist2 = (6 - dx) < (6 - dy) ? (6 - dx) : (6 - dy);
        int edge = dist < dist2 ? dist : dist2;
        dark = (edge == 0 || edge == 2 || edge == 3);
      }
      setModule(grid, isFunc, size, ox + dx, oy + dy, dark);
    }
  }
}

void drawAlignment(uint8_t* grid, uint8_t* isFunc, uint8_t size, int cx, int cy) {
  for (int dy = -2; dy <= 2; ++dy) {
    for (int dx = -2; dx <= 2; ++dx) {
      int adx = dx < 0 ? -dx : dx;
      int ady = dy < 0 ? -dy : dy;
      setModule(grid, isFunc, size, cx + dx, cy + dy, (adx > ady ? adx : ady) != 1);
    }
  }
}

void drawFormatBits(uint8_t* grid, uint8_t* isFunc, uint8_t size, uint8_t mask) {
  uint16_t data = static_cast<uint16_t>((0x01U << 3) | mask);
  uint16_t rem = data;
  for (int i = 0; i < 10; ++i) {
    rem = static_cast<uint16_t>((rem << 1) ^ (((rem >> 9) & 1U) * 0x537U));
  }
  uint16_t bits = static_cast<uint16_t>(((data << 10) | rem) ^ 0x5412U);

  for (int i = 0; i <= 5; ++i) setModule(grid, isFunc, size, 8, i, ((bits >> i) & 1U) != 0);
  setModule(grid, isFunc, size, 8, 7, ((bits >> 6) & 1U) != 0);
  setModule(grid, isFunc, size, 8, 8, ((bits >> 7) & 1U) != 0);
  setModule(grid, isFunc, size, 7, 8, ((bits >> 8) & 1U) != 0);
  for (int i = 9; i < 15; ++i) setModule(grid, isFunc, size, 14 - i, 8, ((bits >> i) & 1U) != 0);

  for (int i = 0; i < 8; ++i) setModule(grid, isFunc, size, size - 1 - i, 8, ((bits >> i) & 1U) != 0);
  for (int i = 8; i < 15; ++i) setModule(grid, isFunc, size, 8, size - 15 + i, ((bits >> i) & 1U) != 0);
  setModule(grid, isFunc, size, 8, size - 8, true);
}

bool maskBit(uint8_t mask, int x, int y) {
  switch (mask) {
    case 0: return ((x + y) & 1) == 0;
    case 1: return (y & 1) == 0;
    case 2: return (x % 3) == 0;
    case 3: return ((x + y) % 3) == 0;
    case 4: return (((y / 2) + (x / 3)) & 1) == 0;
    case 5: return ((x * y) % 2 + (x * y) % 3) == 0;
    case 6: return ((((x * y) % 2) + ((x * y) % 3)) & 1) == 0;
    default: return ((((x + y) % 2) + ((x * y) % 3)) & 1) == 0;
  }
}

int penaltyScore(const uint8_t* grid, uint8_t size) {
  int score = 0;
  for (int y = 0; y < size; ++y) {
    int run = 1;
    bool prev = getBit(grid, static_cast<size_t>(y) * size);
    for (int x = 1; x < size; ++x) {
      bool cur = getBit(grid, static_cast<size_t>(y) * size + x);
      if (cur == prev) ++run;
      else { if (run >= 5) score += 3 + (run - 5); prev = cur; run = 1; }
    }
    if (run >= 5) score += 3 + (run - 5);
  }
  for (int x = 0; x < size; ++x) {
    int run = 1;
    bool prev = getBit(grid, x);
    for (int y = 1; y < size; ++y) {
      bool cur = getBit(grid, static_cast<size_t>(y) * size + x);
      if (cur == prev) ++run;
      else { if (run >= 5) score += 3 + (run - 5); prev = cur; run = 1; }
    }
    if (run >= 5) score += 3 + (run - 5);
  }
  for (int y = 0; y + 1 < size; ++y) {
    for (int x = 0; x + 1 < size; ++x) {
      bool c = getBit(grid, static_cast<size_t>(y) * size + x);
      if (c == getBit(grid, static_cast<size_t>(y) * size + x + 1) &&
          c == getBit(grid, static_cast<size_t>(y + 1) * size + x) &&
          c == getBit(grid, static_cast<size_t>(y + 1) * size + x + 1)) {
        score += 3;
      }
    }
  }
  return score;
}
}  // namespace

bool QrMatrix::encode(const char* text) {
  if (!text) return false;
  size_t len = strlen(text);
  const VersionInfo* info = nullptr;
  for (const auto& v : kVersions) {
    if (len + 2 <= v.dataBytes) {
      info = &v;
      break;
    }
  }
  if (!info) return false;

  uint8_t codewords[100] = {0};
  size_t bitLen = 0;
  appendBits(codewords, bitLen, 0x4, 4);
  appendBits(codewords, bitLen, static_cast<uint32_t>(len), 8);
  for (size_t i = 0; i < len; ++i) {
    appendBits(codewords, bitLen, static_cast<uint8_t>(text[i]), 8);
  }
  size_t maxDataBits = static_cast<size_t>(info->dataBytes) * 8U;
  size_t termBits = maxDataBits - bitLen;
  if (termBits > 4) termBits = 4;
  appendBits(codewords, bitLen, 0, static_cast<uint8_t>(termBits));
  while (bitLen & 7U) appendBits(codewords, bitLen, 0, 1);

  size_t idx = bitLen >> 3;
  uint8_t pad = 0xEC;
  while (idx < info->dataBytes) {
    codewords[idx++] = pad;
    pad = (pad == 0xEC) ? 0x11 : 0xEC;
  }
  rsComputeRemainder(codewords, info->dataBytes, info->ecBytes, codewords + info->dataBytes);
  size_t totalBits = static_cast<size_t>(info->dataBytes + info->ecBytes) * 8U;

  // 全部矩阵按 1 bit/module 压缩（总栈占用 < 800 字节）
  uint8_t baseGrid[kGridBytes] = {0};
  uint8_t isFunc[kGridBytes] = {0};
  uint8_t s = info->size;

  drawFinder(baseGrid, isFunc, s, 0, 0);
  drawFinder(baseGrid, isFunc, s, s - 7, 0);
  drawFinder(baseGrid, isFunc, s, 0, s - 7);
  for (int i = 8; i < s - 8; ++i) {
    setModule(baseGrid, isFunc, s, i, 6, (i & 1) == 0);
    setModule(baseGrid, isFunc, s, 6, i, (i & 1) == 0);
  }
  if (info->alignCenter > 0) {
    drawAlignment(baseGrid, isFunc, s, info->alignCenter, info->alignCenter);
  }
  drawFormatBits(baseGrid, isFunc, s, 0);

  size_t bitIdx = 0;
  for (int right = s - 1; right >= 1; right -= 2) {
    if (right == 6) right = 5;
    for (int vert = 0; vert < s; ++vert) {
      for (int j = 0; j < 2; ++j) {
        int x = right - j;
        bool upward = (((right + 1) & 2) == 0);
        int y = upward ? (s - 1 - vert) : vert;
        size_t pos = static_cast<size_t>(y) * s + x;
        if (!getBit(isFunc, pos) && bitIdx < totalBits) {
          bool dark = ((codewords[bitIdx >> 3] >> (7 - (bitIdx & 7))) & 1U) != 0;
          putBit(baseGrid, pos, dark);
          ++bitIdx;
        }
      }
    }
  }

  int bestScore = 0x7FFFFFFF;
  uint8_t bestGrid[kGridBytes] = {0};
  uint8_t cand[kGridBytes];
  for (uint8_t mask = 0; mask < 8; ++mask) {
    memcpy(cand, baseGrid, kGridBytes);
    for (int y = 0; y < s; ++y) {
      for (int x = 0; x < s; ++x) {
        size_t pos = static_cast<size_t>(y) * s + x;
        if (!getBit(isFunc, pos) && maskBit(mask, x, y)) {
          putBit(cand, pos, !getBit(cand, pos));
        }
      }
    }
    drawFormatBits(cand, isFunc, s, mask);
    int sc = penaltyScore(cand, s);
    if (sc < bestScore) {
      bestScore = sc;
      memcpy(bestGrid, cand, kGridBytes);
    }
  }

  size_ = s;
  memcpy(modules_, bestGrid, kGridBytes);
  return true;
}

bool QrMatrix::isDark(uint8_t x, uint8_t y) const {
  if (x >= size_ || y >= size_) return false;
  return getBit(modules_, static_cast<size_t>(y) * size_ + x);
}

}  // namespace net

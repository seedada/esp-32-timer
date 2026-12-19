#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace SoftSD {

/**
 * 功能：计算 SD 数据块 CRC16-CCITT（多项式 0x1021）。
 * 参数：data 字节缓冲区指针，size 字节长度。
 * 用法：uint16_t crc = SoftSD::crc16(sectorBuf, 512);
 */
inline uint16_t crc16(const uint8_t* data, size_t size) {
  uint16_t crc = 0;
  while (size--) {
    crc ^= uint16_t(*data++) << 8;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc & 0x8000) ? uint16_t((crc << 1) ^ 0x1021) : uint16_t(crc << 1);
    }
  }
  return crc;
}

/**
 * 功能：计算 SD 协议通用 CRC7（多项式 0x09）并附带停止位 1。
 * 参数：data 字节缓冲区指针，size 字节长度（命令帧传 5，CSD 校验传 15）。
 * 用法：uint8_t tail = SoftSD::crc7(csd, 15);
 */
inline uint8_t crc7(const uint8_t* data, size_t size) {
  uint8_t crc = 0;
  for (size_t i = 0; i < size; ++i) {
    for (uint8_t mask = 0x80; mask; mask >>= 1) {
      bool feedback = ((crc & 0x40) != 0) != ((data[i] & mask) != 0);
      crc = uint8_t(crc << 1) & 0x7F;
      if (feedback) {
        crc ^= 0x09;
      }
    }
  }
  return uint8_t((crc << 1) | 1);
}

/**
 * 功能：计算 5 字节 SD 命令头的 CRC7 并附带停止位 1。
 * 参数：data 指向 5 字节命令帧（命令号 + 32 位大端参数）。
 * 用法：uint8_t tail = SoftSD::commandCrc(header);
 */
inline uint8_t commandCrc(const uint8_t* data) {
  return crc7(data, 5);
}

/**
 * 功能：校验 16 字节 CSD 内部 CRC7（前 15 字节 CRC7 + 停止位 1 须等于第 16 字节）。
 * 参数：csd 指向 CMD9 返回的 16 字节 CSD。
 * 用法：bool ok = SoftSD::verifyCsdCrc7(csd);
 */
inline bool verifyCsdCrc7(const uint8_t* csd) {
  return crc7(csd, 15) == csd[15];
}

/**
 * 功能：从 16 字节 CSD v1/v2 寄存器解码 512 字节扇区总数。
 * 参数：csd 指向 CMD9 返回的 16 字节 CSD 内容。
 * 用法：uint32_t totalSectors = SoftSD::decodeSectorCount(csd);
 */
inline uint32_t decodeSectorCount(const uint8_t* csd) {
  uint64_t count = 0;
  if ((csd[0] >> 6) == 1) {
    uint32_t cSize = (uint32_t(csd[7] & 63) << 16) | (uint32_t(csd[8]) << 8) | csd[9];
    count = (uint64_t(cSize) + 1) * 1024;
  } else if ((csd[0] >> 6) == 0) {
    unsigned blockBits = csd[5] & 15;
    if (blockBits < 9 || blockBits > 11) {
      return 0;
    }
    uint32_t cSize = (uint32_t(csd[6] & 3) << 10) | (uint32_t(csd[7]) << 2) | (csd[8] >> 6);
    unsigned mult = ((csd[9] & 3) << 1) | (csd[10] >> 7);
    count = (uint64_t(cSize) + 1) * (uint64_t(1) << (mult + 2)) * (uint64_t(1) << blockBits) / 512;
  }
  return count && count <= UINT32_MAX ? uint32_t(count) : 0;
}

/**
 * 功能：在卡片将 CMD9 尾部 3 字节置零时，严格校验 CSD v1/v2 固定结构字段是否合法。
 * 参数：csd 16 字节 CSD、sectors 解码出的 512 字节扇区数、blockAddress 是否为块寻址卡。
 * 用法：bool ok = SoftSD::isValidCsdStructure(csd, sectors, blockAddress);
 */
inline bool isValidCsdStructure(const uint8_t* csd, uint32_t sectors, bool blockAddress) {
  if (!sectors) {
    return false;
  }
  uint8_t structure = csd[0] >> 6;
  if (structure == 1) {
    // SDHC/SDXC v2.0 规范固定约束：读写块长 512B、TAAC=0x0E、NSAC=0x00、ERASE_BLK_EN=1
    unsigned readBits = csd[5] & 0x0F;
    unsigned writeBits = ((csd[12] & 0x03) << 2) | (csd[13] >> 6);
    unsigned eraseBlkEn = (csd[10] >> 6) & 0x01;
    return readBits == 9 && writeBits == 9 && eraseBlkEn == 1 && csd[1] == 0x0E && csd[2] == 0x00;
  }
  if (structure == 0) {
    unsigned readBits = csd[5] & 0x0F;
    unsigned writeBits = ((csd[12] & 0x03) << 2) | (csd[13] >> 6);
    return (!blockAddress && sectors <= 0x800000UL) && readBits >= 9 && readBits <= 11 &&
           writeBits >= 9 && writeBits <= 11;
  }
  return false;
}

/**
 * 功能：记录最近一次 SD 协议操作的阶段与原始响应，供接口诊断使用而不触发额外总线访问。
 * 参数：r7 保存 CMD8 完整 32 位回包，便于核对高 20 位保留位与低 12 位电压/回显特征。
 * 用法：const SoftSD::Diagnostic& d = card.diagnostic();
 */
struct Diagnostic {
  const char* stage = "not_started";
  const char* error = "none";
  uint8_t command = 0xFF;
  uint8_t response = 0xFF;
  uint8_t token = 0xFF;
  uint8_t cmd59R1 = 0xFF;
  bool cmd59Accepted = false;
  bool crcStrict = true;
  uint32_t argument = 0;
  uint32_t r7 = 0;
  uint32_t ocr = 0;
  uint32_t elapsedMs = 0;
  uint16_t expectedCrc = 0;
  uint16_t receivedCrc = 0;
  uint8_t csd[16] = {};
  bool hasCsd = false;
  bool csdCrc7Ok = false;
  bool csdUsedCrc7Fallback = false;
  bool csdUsedStructFallback = false;
  uint32_t csdSectors = 0;
};

/**
 * 功能：基于软件 SPI mode0 实现 SD v1/v2、SDSC/SDHC 初始化与单扇区读写。
 * 参数：Bus 需提供 transfer(uint8_t)、select(bool)、now()、pause() 四个方法。
 * 用法：SoftSD::Card<GpioBus> card(bus); if (card.begin()) card.read(0, buf);
 */
template <class Bus>
class Card {
 public:
  explicit Card(Bus& bus) : io(bus) {}

  bool begin() {
    resetDiagnostic("power_clocks");
    ready = false;
    blockAddress = false;
    crcStrict_ = true;
    count = 0;
    io.select(false);
    for (int i = 0; i < 10; ++i) {
      io.transfer(0xFF);
    }

    uint32_t start = io.now();
    uint8_t response = 0xFF;
    do {
      response = command(0, 0, "cmd0_reset");
      release();
      if (response == 1) {
        break;
      }
      io.pause();
    } while (uint32_t(io.now() - start) < 1000);
    if (response != 1) {
      return fail("cmd0_timeout");
    }

    response = command(8, 0x1AA, "cmd8_interface");
    bool version2 = (response == 1);
    if (version2) {
      for (int i = 0; i < 4; ++i) {
        info.r7 = (info.r7 << 8) | io.transfer(0xFF);
      }
      release();
      info.stage = "cmd8_r7";
      // 原厂反汇编仅核对低位特征，且实机日志测得 r7=0xF00001AA；
      // 按 SD SPI 规范校验低 12 位（电压 0x1 + 回显 0xAA），同时保留完整 32 位 r7 供诊断。
      if ((info.r7 & 0x0FFFU) != 0x01AAU) {
        return fail("r7_mismatch");
      }
    } else {
      release();
      if (response != 5) {
        return fail("r1_unexpected");
      }
    }

    start = io.now();
    do {
      response = command(55, 0, "cmd55_prefix");
      release();
      if (response > 1) {
        return fail("r1_unexpected");
      }
      response = command(41, version2 ? 0x40000000UL : 0UL, "acmd41_initialize");
      release();
      if (response == 0) {
        break;
      }
      if (response != 1) {
        return fail("r1_unexpected");
      }
      io.pause();
    } while (uint32_t(io.now() - start) < 2000);
    if (response != 0) {
      return fail("acmd41_timeout");
    }

    response = command(58, 0, "cmd58_ocr");
    if (response != 0) {
      return fail("r1_unexpected");
    }
    for (int i = 0; i < 4; ++i) {
      info.ocr = (info.ocr << 8) | io.transfer(0xFF);
    }
    release();
    if (!(info.ocr & 0x80000000UL) || !(info.ocr & 0x00FF8000UL)) {
      return fail("ocr_invalid");
    }

    blockAddress = version2 && (info.ocr & 0x40000000UL);
    if (!blockAddress) {
      response = command(16, 512, "cmd16_block_length");
      release();
      if (response != 0) {
        return fail("r1_unexpected");
      }
    }

    // 对齐 ESP32 官方 SD 驱动：主动探测 CMD59(1)；无论卡片是否接受，后续都以真实回包判定。
    uint8_t c59 = command(59, 1, "cmd59_crc_on");
    release();
    info.cmd59R1 = c59;
    info.cmd59Accepted = (c59 == 0);

    uint8_t csd[16];
    response = command(9, 0, "cmd9_csd");
    if (response != 0) {
      return fail("r1_unexpected");
    }
    if (!receive(csd, sizeof(csd), true)) {
      return fail("data_receive_failed");
    }
    release();
    info.stage = "csd_capacity";
    count = info.csdSectors;
    if (!count || (!blockAddress && count > 0x800000UL)) {
      return fail("capacity_invalid");
    }
    // 实机已证实该卡接受 CMD59(1) 且 CMD17 真实返回匹配的 CRC16（0x7A86 == 0x7A86）；
    // 因此数据扇区读取始终保持全严格 CRC16 校验，仅 CMD9 保留受限零尾结构校验。
    crcStrict_ = true;
    info.crcStrict = true;
    ready = true;
    info.stage = "card_ready";
    finish();
    return true;
  }

  bool available() const { return ready; }
  uint32_t sectorCount() const { return count; }
  const Diagnostic& diagnostic() const { return info; }

  bool read(uint32_t sector, uint8_t* data) {
    resetDiagnostic("read_validate");
    if (!ready) {
      return reject("not_ready");
    }
    if (!data || sector >= count) {
      return reject("invalid_argument");
    }
    if (command(17, address(sector), "cmd17_read") != 0) {
      return fail("r1_unexpected");
    }
    if (!receive(data, 512)) {
      return fail("data_receive_failed");
    }
    release();
    finish();
    return true;
  }

  bool write(uint32_t sector, const uint8_t* data) {
    resetDiagnostic("write_validate");
    if (!ready) {
      return reject("not_ready");
    }
    if (!data || sector >= count) {
      return reject("invalid_argument");
    }
    if (command(24, address(sector), "cmd24_write") != 0) {
      return fail("r1_unexpected");
    }
    io.transfer(0xFF);
    io.transfer(0xFE);
    for (int i = 0; i < 512; ++i) {
      io.transfer(data[i]);
    }
    uint16_t crc = crc16(data, 512);
    io.transfer(crc >> 8);
    io.transfer(crc & 0xFF);
    uint32_t start = io.now();
    do {
      info.token = io.transfer(0xFF);
      if (info.token != 0xFF) {
        break;
      }
    } while (uint32_t(io.now() - start) < 100);
    if ((info.token & 31) != 5) {
      return fail("write_rejected");
    }
    if (!waitReady(1000)) {
      return fail("write_busy_timeout");
    }
    release();
    finish();
    return true;
  }

  bool sync() {
    resetDiagnostic("sync");
    if (!ready) {
      return reject("not_ready");
    }
    io.select(true);
    if (!waitReady(1000)) {
      return fail("sync_busy_timeout");
    }
    release();
    finish();
    return true;
  }

 private:
  Bus& io;
  bool ready = false;
  bool blockAddress = false;
  bool crcStrict_ = true;
  uint32_t count = 0;
  uint32_t operationStart = 0;
  Diagnostic info;

  uint32_t address(uint32_t sector) const { return blockAddress ? sector : sector * 512UL; }

  void resetDiagnostic(const char* stage) {
    info = Diagnostic();
    info.stage = stage;
    operationStart = io.now();
  }

  void finish() { info.elapsedMs = uint32_t(io.now() - operationStart); }

  bool reject(const char* error) {
    if (strcmp(info.error, "none") == 0) {
      info.error = error;
    }
    finish();
    return false;
  }

  bool fail(const char* error) {
    release();
    return reject(error);
  }

  void release() {
    io.select(false);
    io.transfer(0xFF);
  }

  bool waitReady(uint32_t timeoutMs) {
    uint32_t start = io.now();
    do {
      if (io.transfer(0xFF) == 0xFF) {
        return true;
      }
    } while (uint32_t(io.now() - start) < timeoutMs);
    return false;
  }

  uint8_t command(uint8_t cmd, uint32_t arg, const char* stage) {
    info.stage = stage;
    info.error = "none";
    info.command = cmd;
    info.argument = arg;
    info.response = 0xFF;
    info.token = 0xFF;
    info.expectedCrc = 0;
    info.receivedCrc = 0;
    release();
    io.select(true);
    // CMD0 必须在忙状态下也能发出，否则 MISO 持低时卡永远无法复位
    if (cmd != 0 && !waitReady(500)) {
      reject("command_busy_timeout");
      return 0xFF;
    }
    uint8_t header[5] = {
        uint8_t(0x40 | cmd), uint8_t(arg >> 24), uint8_t(arg >> 16), uint8_t(arg >> 8), uint8_t(arg)};
    for (uint8_t byte : header) {
      io.transfer(byte);
    }
    io.transfer(commandCrc(header));
    for (int i = 0; i < 16; ++i) {
      info.response = io.transfer(0xFF);
      if (!(info.response & 0x80)) {
        return info.response;
      }
    }
    reject("r1_timeout");
    return 0xFF;
  }

  bool receive(uint8_t* data, size_t size, bool allowCsdCrc7Fallback = false) {
    uint32_t start = io.now();
    do {
      info.token = io.transfer(0xFF);
      if (info.token == 0xFE) {
        break;
      }
      if (info.token != 0xFF) {
        return reject("data_token_invalid");
      }
    } while (uint32_t(io.now() - start) < 500);
    if (info.token != 0xFE) {
      return reject("data_token_timeout");
    }
    for (size_t i = 0; i < size; ++i) {
      data[i] = io.transfer(0xFF);
    }
    info.receivedCrc = uint16_t(io.transfer(0xFF)) << 8;
    info.receivedCrc |= io.transfer(0xFF);
    info.expectedCrc = crc16(data, size);

    if (allowCsdCrc7Fallback && size == 16) {
      memcpy(info.csd, data, 16);
      info.hasCsd = true;
      info.csdCrc7Ok = verifyCsdCrc7(data);
      info.csdSectors = decodeSectorCount(data);
    }

    if (info.receivedCrc == info.expectedCrc) {
      return true;
    }
    if (allowCsdCrc7Fallback && size == 16 && info.receivedCrc == 0x0000) {
      // 分支 1：尾 CRC16 置零但 CSD 内部 CRC7 严格通过
      if (info.csdCrc7Ok) {
        info.csdUsedCrc7Fallback = true;
        return true;
      }
      // 分支 2：兼容实机卡片（CMD9 尾 3 字节 csd[15]/CRC16 全置 0x00）且 CSD 结构字段完全合法
      if (data[15] == 0x00 && isValidCsdStructure(data, info.csdSectors, blockAddress)) {
        info.csdUsedStructFallback = true;
        return true;
      }
    }
    return reject("crc_mismatch");
  }
};

}  // namespace SoftSD

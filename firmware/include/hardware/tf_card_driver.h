#pragma once
#include <Arduino.h>
#include <FS.h>
#include "soft_sd_protocol.h"

/**
 * 功能：保存 TF 卡启动挂载与受控写入门禁的分层诊断快照。
 * 参数：readOnly 默认为 true；仅在 /hist3/ 受控写入窗口内临时解锁 diskWrite。
 * 用法：const TfCardDiagnostic& d = tfCard.diagnostic();
 */
struct TfCardDiagnostic {
  const char* stage = "not_started";
  const char* error = "none";
  int32_t espError = 0;
  int32_t fatResult = 0;
  uint32_t elapsedMs = 0;
  uint32_t sectorCount = 0;
  bool cardReady = false;
  bool mounted = false;
  bool readOnly = true;

  // 以下字段在 sdCard.begin() 结束时冻结，不被后续 CMD17 覆盖
  uint32_t cmd8R7 = 0;
  uint8_t cmd59R1 = 0xFF;
  bool cmd59Accepted = false;
  bool crcStrict = true;
  uint16_t cmd9ExpectedCrc = 0;
  uint16_t cmd9ReceivedCrc = 0;
  uint8_t csd[16] = {};
  bool hasCsd = false;
  bool csdCrc7Ok = false;
  bool csdUsedCrc7Fallback = false;
  bool csdUsedStructFallback = false;
  uint32_t csdSectors = 0;

  // 以下字段在只读探测第 0 扇区后冻结
  bool sector0ReadOk = false;
  uint16_t sector0Sig = 0;
  uint16_t sector0ExpectedCrc = 0;
  uint16_t sector0ReceivedCrc = 0;
  uint16_t sector0NonZero = 0;
  uint8_t sector0PartType = 0;
  const char* sector0Error = "not_read";

  // 只读挂载成功后统计根目录信息
  uint16_t rootFileCount = 0;
  char rootFilesSample[96] = {};

  // 受控写入门禁与一次性写读自检状态
  bool writeUnlocked = false;
  bool writeFaulted = false;
  bool lastProbeOk = false;
  uint32_t lastProbeEpoch = 0;
  char lastProbeMsg[48] = {};
  char lastWriteError[64] = {};

  SoftSD::Diagnostic protocol;
};

/**
 * 功能：将软件 SPI（GPIO 14/15/16/13）TF 卡挂载为 Arduino fs::FS；
 *       默认强制只读（RES_WRPRT）且严禁自动格式化，仅允许通过 ScopedWriteUnlock 临时写 /hist3/。
 * 参数：引脚固定来自 board_pins.h，避免与屏幕 D0(GPIO12) 冲突。
 * 用法：TfCardDriver::ScopedReadLock lock(tfCard); if (lock.locked()) { File f = tfCard.open("/hist3/probe.tmp", FILE_READ); }
 */
class TfCardDriver : public fs::FS {
 public:
  /**
   * 功能：RAII 只读互斥锁，防止 WebServer 与主循环并发驱动软件 SPI 总线。
   */
  class ScopedReadLock {
   public:
    explicit ScopedReadLock(TfCardDriver& driver, uint32_t timeoutMs = 5000);
    ~ScopedReadLock();
    bool locked() const { return locked_; }
    ScopedReadLock(const ScopedReadLock&) = delete;
    ScopedReadLock& operator=(const ScopedReadLock&) = delete;

   private:
    TfCardDriver& driver_;
    bool locked_ = false;
  };

  /**
   * 功能：RAII 受控写锁；析构时严格按「CTRL_SYNC → 重新锁定 RES_WRPRT → 释放互斥锁」顺序执行，
   *       避免 FatFs 脏缓存滞后到后续只读操作才回写。
   */
  class ScopedWriteUnlock {
   public:
    explicit ScopedWriteUnlock(TfCardDriver& driver, uint32_t timeoutMs = 5000);
    ~ScopedWriteUnlock();
    bool writable() const { return writable_; }
    ScopedWriteUnlock(const ScopedWriteUnlock&) = delete;
    ScopedWriteUnlock& operator=(const ScopedWriteUnlock&) = delete;

   private:
    TfCardDriver& driver_;
    bool locked_ = false;
    bool writable_ = false;
  };

  TfCardDriver();
  // 仅持有读写锁时用来构造 FatFs 文件名，例如 snprintf(path, n, "%c:/hist3", tfCard.volume());
  char volume() const;
  uint32_t generation() const { return mountGeneration_ * 2 + diagnostic().mounted; }
  bool begin();
  void end();

  bool lockIo(uint32_t timeoutMs = 5000);
  void unlockIo();

  const TfCardDiagnostic& diagnostic() const;
  bool isWriteFaulted() const;
  void setWriteFault(const char* reason);
  void setLastWriteError(const char* err);
  void restoreProbeState(bool ok, uint32_t epoch, const char* msg, const char* lastErr);
  bool runWriteProbe(uint32_t nowEpoch, String& messageOut);

  String csdHexText() const;
  uint32_t capacityMb() const;
  String errorSummary() const;

 private:
  uint32_t mountGeneration_ = 0;
  bool enterWriteWindow();
  void leaveWriteWindow();
};

extern TfCardDriver tfCard;

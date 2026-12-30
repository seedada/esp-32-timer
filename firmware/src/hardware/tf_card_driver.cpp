#include "hardware/tf_card_driver.h"
#include "latency.h"
#include "hardware/board_pins.h"
#include "storage/history_logic.h"
#include <driver/gpio.h>
#include <diskio_impl.h>
#include <esp_vfs_fat.h>
#include <ff.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <vfs_api.h>

namespace {

/**
 * 功能：基于 GPIO 14/15/16/13 实现软件 SPI mode0 总线，彻底避开与屏幕 D0 冲突的 GPIO12。
 * 参数：无；所有引脚均取自 board_pins.h。
 * 用法：SoftSD::Card<SoftSpiBus> card(bus);
 */
struct SoftSpiBus {
  void begin() {
    // 先拉高 CS 释放片选，再配置其余线；MISO 仅设为上拉输入
    digitalWrite(CLOCK_SD_CS, HIGH);
    pinMode(CLOCK_SD_CS, OUTPUT);
    digitalWrite(CLOCK_SD_SCLK, LOW);
    pinMode(CLOCK_SD_SCLK, OUTPUT);
    digitalWrite(CLOCK_SD_MOSI, HIGH);
    pinMode(CLOCK_SD_MOSI, OUTPUT);
    pinMode(CLOCK_SD_MISO, INPUT_PULLUP);
  }

  void select(bool active) {
    gpio_set_level(gpio_num_t(CLOCK_SD_CS), active ? 0 : 1);
  }

  uint32_t now() { return millis(); }
  void pause() { delay(1); }

  uint8_t transfer(uint8_t value) {
    uint8_t input = 0;
    for (uint8_t mask = 0x80; mask; mask >>= 1) {
      gpio_set_level(gpio_num_t(CLOCK_SD_MOSI), (value & mask) ? 1 : 0);
      // 半周期 2us 保证时钟低于 250kHz，兼顾 SD 初始化阶段低于 400kHz 的规范要求
      delayMicroseconds(2);
      gpio_set_level(gpio_num_t(CLOCK_SD_SCLK), 1);
      delayMicroseconds(2);
      input = uint8_t((input << 1) | gpio_get_level(gpio_num_t(CLOCK_SD_MISO)));
      gpio_set_level(gpio_num_t(CLOCK_SD_SCLK), 0);
    }
    return input;
  }
};

SoftSpiBus spiBus;
SoftSD::Card<SoftSpiBus> sdCard(spiBus);
BYTE fatDrive = FF_DRV_NOT_USED;
constexpr const char* kMountPath = "/clock-sd";
bool isMounted = false;
TfCardDiagnostic bootDiag;
uint32_t bootStartMs = 0;
SemaphoreHandle_t tfIoMutex = nullptr;
volatile bool writeUnlocked = false;

void ensureMutex() {
  if (!tfIoMutex) {
    tfIoMutex = xSemaphoreCreateMutex();
  }
}

bool captureInitSnapshot() {
  const SoftSD::Diagnostic& p = sdCard.diagnostic();
  bootDiag.cmd8R7 = p.r7;
  bootDiag.cmd59R1 = p.cmd59R1;
  bootDiag.cmd59Accepted = p.cmd59Accepted;
  bootDiag.crcStrict = p.crcStrict;
  bootDiag.hasCsd = p.hasCsd;
  bootDiag.csdCrc7Ok = p.csdCrc7Ok;
  bootDiag.csdUsedCrc7Fallback = p.csdUsedCrc7Fallback;
  bootDiag.csdUsedStructFallback = p.csdUsedStructFallback;
  bootDiag.csdSectors = p.csdSectors;
  if (p.hasCsd) {
    memcpy(bootDiag.csd, p.csd, sizeof(bootDiag.csd));
  }
  if (p.command == 9 || p.hasCsd) {
    bootDiag.cmd9ExpectedCrc = p.expectedCrc;
    bootDiag.cmd9ReceivedCrc = p.receivedCrc;
  }
  return p.hasCsd;
}

void probeSector0() {
  uint8_t sector0[512];
  if (!sdCard.read(0, sector0)) {
    const SoftSD::Diagnostic& p = sdCard.diagnostic();
    bootDiag.sector0ReadOk = false;
    bootDiag.sector0ExpectedCrc = p.expectedCrc;
    bootDiag.sector0ReceivedCrc = p.receivedCrc;
    bootDiag.sector0Error = p.error;
    return;
  }
  const SoftSD::Diagnostic& p = sdCard.diagnostic();
  bootDiag.sector0ReadOk = true;
  bootDiag.sector0ExpectedCrc = p.expectedCrc;
  bootDiag.sector0ReceivedCrc = p.receivedCrc;
  bootDiag.sector0Sig = uint16_t((uint16_t(sector0[510]) << 8) | sector0[511]);
  bootDiag.sector0PartType = sector0[450];
  bootDiag.sector0Error = "ok";
  uint16_t nonZero = 0;
  for (uint8_t b : sector0) {
    if (b != 0) {
      ++nonZero;
    }
  }
  bootDiag.sector0NonZero = nonZero;
}

void scanRootDirectory(const char* volume) {
  FF_DIR dir;
  FILINFO fno;
  if (f_opendir(&dir, volume) != FR_OK) {
    return;
  }
  uint16_t count = 0;
  size_t pos = 0;
  bootDiag.rootFilesSample[0] = '\0';
  while (f_readdir(&dir, &fno) == FR_OK && fno.fname[0] != '\0') {
    ++count;
    if (count <= 3) {
      int written = snprintf(bootDiag.rootFilesSample + pos,
                             sizeof(bootDiag.rootFilesSample) - pos,
                             "%s%s",
                             pos > 0 ? ", " : "",
                             fno.fname);
      if (written > 0 && size_t(written) < sizeof(bootDiag.rootFilesSample) - pos) {
        pos += size_t(written);
      }
    }
  }
  f_closedir(&dir);
  bootDiag.rootFileCount = count;
}

void logCsdSnapshot() {
  if (!bootDiag.hasCsd) {
    Serial.printf("[TF] no CSD captured (stage=%s error=%s CMD=%u R1=0x%02X R7=0x%08lX C59=0x%02X)\n",
                  bootDiag.protocol.stage,
                  bootDiag.protocol.error,
                  bootDiag.protocol.command,
                  bootDiag.protocol.response,
                  static_cast<unsigned long>(bootDiag.cmd8R7),
                  bootDiag.cmd59R1);
    return;
  }
  char hexBuf[33];
  for (int i = 0; i < 16; ++i) {
    snprintf(hexBuf + i * 2, 3, "%02X", bootDiag.csd[i]);
  }
  uint32_t mb = uint32_t((uint64_t(bootDiag.csdSectors) * 512ULL) / (1024ULL * 1024ULL));
  Serial.printf(
      "[TF] R7=0x%08lX C59=0x%02X CSD=%s CRC16 e=0x%04X r=0x%04X C7=%s fbC7=%d fbSt=%d strict=%d "
      "sectors=%lu (%lu MB)\n",
      static_cast<unsigned long>(bootDiag.cmd8R7),
      bootDiag.cmd59R1,
      hexBuf,
      bootDiag.cmd9ExpectedCrc,
      bootDiag.cmd9ReceivedCrc,
      bootDiag.csdCrc7Ok ? "OK" : "FAIL",
      bootDiag.csdUsedCrc7Fallback ? 1 : 0,
      bootDiag.csdUsedStructFallback ? 1 : 0,
      bootDiag.crcStrict ? 1 : 0,
      static_cast<unsigned long>(bootDiag.csdSectors),
      static_cast<unsigned long>(mb));
}

bool recordDiagnostic(const char* stage,
                      const char* error,
                      int32_t espErr = ESP_OK,
                      int32_t fatRes = FR_OK) {
  bootDiag.stage = stage;
  bootDiag.error = error;
  bootDiag.espError = espErr;
  bootDiag.fatResult = fatRes;
  bootDiag.protocol = sdCard.diagnostic();
  bootDiag.cardReady = sdCard.available();
  bootDiag.mounted = isMounted;
  bootDiag.sectorCount = sdCard.sectorCount();
  bootDiag.elapsedMs = uint32_t(millis() - bootStartMs);
  return isMounted;
}

DSTATUS diskStatus(BYTE pdrv) {
  return (pdrv == fatDrive && sdCard.available()) ? 0 : STA_NOINIT;
}

DRESULT diskRead(BYTE pdrv, BYTE* data, DWORD sector, UINT count) {
  if (diskStatus(pdrv)) {
    return RES_NOTRDY;
  }
  if (!data || !count || sector >= sdCard.sectorCount() || count > sdCard.sectorCount() - sector) {
    return RES_PARERR;
  }
  CLOCK_TIME(Read);
  for (UINT i = 0; i < count; ++i) {
    if (!sdCard.read(sector + i, data + size_t(i) * 512)) {
      return RES_ERROR;
    }
  }
  return RES_OK;
}

DRESULT diskWrite(BYTE pdrv, const BYTE* data, DWORD sector, UINT count) {
  if (diskStatus(pdrv)) {
    return RES_NOTRDY;
  }
  // 默认强制只读挂载；仅在 ScopedWriteUnlock 临时写窗口且未发生故障时放行
  if (!writeUnlocked || bootDiag.writeFaulted) {
    return RES_WRPRT;
  }
  if (!data || !count || sector >= sdCard.sectorCount() || count > sdCard.sectorCount() - sector) {
    return RES_PARERR;
  }
  CLOCK_TIME(Write);
  for (UINT i = 0; i < count; ++i) {
    if (!sdCard.write(sector + i, data + size_t(i) * 512)) {
      const SoftSD::Diagnostic& p = sdCard.diagnostic();
      bootDiag.writeFaulted = true;
      snprintf(bootDiag.lastWriteError,
               sizeof(bootDiag.lastWriteError),
               "CMD%u %s R1=0x%02X tok=0x%02X",
               p.command,
               p.error,
               p.response,
               p.token);
      return RES_ERROR;
    }
  }
  return RES_OK;
}

DRESULT diskIoctl(BYTE pdrv, BYTE command, void* data) {
  if (diskStatus(pdrv)) {
    return RES_NOTRDY;
  }
  if (command == CTRL_SYNC) {
    return sdCard.sync() ? RES_OK : RES_ERROR;
  }
  if (!data) {
    return RES_PARERR;
  }
  switch (command) {
    case GET_SECTOR_COUNT:
      *static_cast<DWORD*>(data) = sdCard.sectorCount();
      return RES_OK;
    case GET_SECTOR_SIZE:
      *static_cast<WORD*>(data) = 512;
      return RES_OK;
    case GET_BLOCK_SIZE:
      *static_cast<DWORD*>(data) = 1;
      return RES_OK;
    default:
      return RES_PARERR;
  }
}

const ff_diskio_impl_t kDiskOps = {diskStatus, diskStatus, diskRead, diskWrite, diskIoctl};

}  // namespace

TfCardDriver tfCard;

TfCardDriver::ScopedReadLock::ScopedReadLock(TfCardDriver& driver, uint32_t timeoutMs)
    : driver_(driver) {
  locked_ = driver_.lockIo(timeoutMs);
}

TfCardDriver::ScopedReadLock::~ScopedReadLock() {
  if (locked_) {
    driver_.unlockIo();
  }
}

TfCardDriver::ScopedWriteUnlock::ScopedWriteUnlock(TfCardDriver& driver, uint32_t timeoutMs)
    : driver_(driver) {
  locked_ = driver_.lockIo(timeoutMs);
  if (locked_) {
    writable_ = driver_.enterWriteWindow();
  }
}

TfCardDriver::ScopedWriteUnlock::~ScopedWriteUnlock() {
  if (writable_) {
    driver_.leaveWriteWindow();
  }
  if (locked_) {
    driver_.unlockIo();
  }
}

TfCardDriver::TfCardDriver() : fs::FS(fs::FSImplPtr(new VFSImpl())) {}

char TfCardDriver::volume() const { return char('0' + fatDrive); }

bool TfCardDriver::lockIo(uint32_t timeoutMs) {
  CLOCK_TIME(Lock);
  ensureMutex();
  return xSemaphoreTake(tfIoMutex, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

void TfCardDriver::unlockIo() {
  if (tfIoMutex) {
    xSemaphoreGive(tfIoMutex);
  }
}

bool TfCardDriver::enterWriteWindow() {
  if (!isMounted || bootDiag.writeFaulted) {
    return false;
  }
  writeUnlocked = true;
  bootDiag.writeUnlocked = true;
  bootDiag.readOnly = false;
  return true;
}

void TfCardDriver::leaveWriteWindow() {
  // 重新上锁前强制同步卡内忙状态，避免 FatFs 脏扇区滞后到只读阶段才触发回写
  if (fatDrive != FF_DRV_NOT_USED) {
    if (diskIoctl(fatDrive, CTRL_SYNC, nullptr) != RES_OK) setWriteFault("TF 同步失败，请重新自检");
  }
  writeUnlocked = false;
  bootDiag.writeUnlocked = false;
  bootDiag.readOnly = true;
}

bool TfCardDriver::begin() {
  ensureMutex();
  if (!lockIo(5000)) {
    return false;
  }
  if (isMounted) {
    unlockIo();
    return true;
  }
  bootDiag = TfCardDiagnostic();
  bootStartMs = millis();
  writeUnlocked = false;

  spiBus.begin();
  bool initOk = sdCard.begin();
  // 无论成功或失败都在扇区 0 与 f_mount(CMD17) 前冻结 CMD8/CMD59/CMD9/CSD 诊断快照
  captureInitSnapshot();
  recordDiagnostic(initOk ? "card_ready" : "card_initialize",
                   initOk ? "none" : "protocol_failed");
  logCsdSnapshot();
  if (!initOk) {
    unlockIo();
    return false;
  }

  probeSector0();
  Serial.printf("[TF] S0 ok=%d sig=0x%04X e=0x%04X r=0x%04X nonZero=%u ptype=0x%02X err=%s\n",
                bootDiag.sector0ReadOk ? 1 : 0,
                bootDiag.sector0Sig,
                bootDiag.sector0ExpectedCrc,
                bootDiag.sector0ReceivedCrc,
                bootDiag.sector0NonZero,
                bootDiag.sector0PartType,
                bootDiag.sector0Error);
  if (!bootDiag.sector0ReadOk) {
    bool ok = recordDiagnostic("sector0_read", "read_failed");
    unlockIo();
    return ok;
  }

  esp_err_t err = ff_diskio_get_drive(&fatDrive);
  if (err != ESP_OK) {
    bool ok = recordDiagnostic("drive_allocate", "no_free_drive", err);
    unlockIo();
    return ok;
  }
  ff_diskio_register(fatDrive, &kDiskOps);

  char volume[3] = {char('0' + fatDrive), ':', 0};
  FATFS* fsObj = nullptr;
  err = esp_vfs_fat_register(kMountPath, volume, 8, &fsObj);
  if (err != ESP_OK) {
    ff_diskio_unregister(fatDrive);
    fatDrive = FF_DRV_NOT_USED;
    bool ok = recordDiagnostic("vfs_register", "vfs_failed", err);
    unlockIo();
    return ok;
  }

  // 严禁自动格式化：挂载失败只记录错误码并卸载句柄，保留卡内用户数据
  FRESULT fatRes = f_mount(fsObj, volume, 1);
  if (fatRes != FR_OK) {
    recordDiagnostic(
        "fat_mount", fatRes == FR_NO_FILESYSTEM ? "no_filesystem" : "fat_failed", ESP_OK, fatRes);
    f_mount(nullptr, volume, 0);
    esp_vfs_fat_unregister_path(kMountPath);
    ff_diskio_unregister(fatDrive);
    fatDrive = FF_DRV_NOT_USED;
    unlockIo();
    return false;
  }

  _impl->mountpoint(kMountPath);
  isMounted = true;
  ++mountGeneration_;
  scanRootDirectory(volume);
  Serial.printf("[TF] RO mounted files=%u sample=[%s]\n",
                bootDiag.rootFileCount,
                bootDiag.rootFilesSample);
  bool ok = recordDiagnostic("mounted", "none");
  unlockIo();
  return ok;
}

void TfCardDriver::end() {
  if (!lockIo(5000)) {
    return;
  }
  if (!isMounted) {
    unlockIo();
    return;
  }
  writeUnlocked = false;
  bootDiag.writeUnlocked = false;
  bootDiag.readOnly = true;
  _impl->mountpoint(nullptr);
  char volume[3] = {char('0' + fatDrive), ':', 0};
  f_mount(nullptr, volume, 0);
  esp_vfs_fat_unregister_path(kMountPath);
  ff_diskio_unregister(fatDrive);
  fatDrive = FF_DRV_NOT_USED;
  isMounted = false;
  bootDiag.mounted = false;
  spiBus.select(false);
  unlockIo();
}

const TfCardDiagnostic& TfCardDriver::diagnostic() const {
  return bootDiag;
}

bool TfCardDriver::isWriteFaulted() const {
  return bootDiag.writeFaulted;
}

void TfCardDriver::setWriteFault(const char* reason) {
  bootDiag.writeFaulted = true;
  setLastWriteError(reason);
}

void TfCardDriver::setLastWriteError(const char* err) {
  strlcpy(bootDiag.lastWriteError, err ? err : "", sizeof(bootDiag.lastWriteError));
}

void TfCardDriver::restoreProbeState(bool ok, uint32_t epoch, const char* msg, const char* lastErr) {
  bootDiag.lastProbeOk = ok;
  bootDiag.lastProbeEpoch = epoch;
  strlcpy(bootDiag.lastProbeMsg, msg ? msg : "", sizeof(bootDiag.lastProbeMsg));
  strlcpy(bootDiag.lastWriteError, lastErr ? lastErr : "", sizeof(bootDiag.lastWriteError));
}

bool TfCardDriver::runWriteProbe(uint32_t nowEpoch, String& messageOut) {
  if (!isMounted) {
    messageOut = "TF 卡未挂载";
    restoreProbeState(false, nowEpoch, messageOut.c_str(), messageOut.c_str());
    return false;
  }
  if (ESP.getMaxAllocHeap() < 32768UL) {
    messageOut = "堆内存偏紧，暂不执行写入自检";
    strlcpy(bootDiag.lastWriteError, messageOut.c_str(), sizeof(bootDiag.lastWriteError));
    return false;
  }

  // 手动发起自检时允许重置历史故障标记重新实测一次 CMD24
  bool writeOk = false;
  String writeDetail;
  {
    if (!lockIo(5000)) {
      messageOut = "TF 总线忙，请稍后重试";
      return false;
    }
    bootDiag.writeFaulted = false;
    bootDiag.lastWriteError[0] = '\0';
    bool opened = enterWriteWindow();
    if (opened) {
      if (!exists(storage::kHistoryDirPath) && !mkdir(storage::kHistoryDirPath)) {
        writeDetail = "创建 /hist3 目录失败";
      } else {
        File f = open(storage::kHistoryProbePath, FILE_WRITE);
        if (!f) {
          writeDetail = bootDiag.lastWriteError[0]
                            ? String(bootDiag.lastWriteError)
                            : String("打开自检文件失败");
        } else {
          size_t expected = strlen(storage::kHistoryProbePayload);
          size_t written = f.print(storage::kHistoryProbePayload);
          f.flush();
          f.close();
          if (written == expected && !bootDiag.writeFaulted) {
            writeOk = true;
          } else {
            writeDetail = bootDiag.lastWriteError[0]
                              ? String(bootDiag.lastWriteError)
                              : String("写入字节数不完整");
          }
        }
      }
      leaveWriteWindow();
      if (bootDiag.writeFaulted) {
        writeOk = false;
        writeDetail = bootDiag.lastWriteError;
      }
    } else {
      writeDetail = "无法进入临时写入窗口";
    }
    unlockIo();
  }

  if (!writeOk) {
    bootDiag.writeFaulted = true;
    messageOut = String("写入失败：") + writeDetail;
    restoreProbeState(false, nowEpoch, "写入自检失败", messageOut.c_str());
    return false;
  }

  // 关闭并回锁后再只读打开逐字节校验，确认内容真正落盘
  bool readMatch = false;
  {
    ScopedReadLock lock(*this, 5000);
    if (lock.locked()) {
      File rf = open(storage::kHistoryProbePath, FILE_READ);
      if (rf) {
        char buf[64];
        size_t expected = strlen(storage::kHistoryProbePayload);
        size_t got = rf.readBytes(buf, sizeof(buf) - 1);
        buf[got] = '\0';
        size_t totalSize = rf.size();
        rf.close();
        readMatch = (totalSize == expected && got == expected &&
                     memcmp(buf, storage::kHistoryProbePayload, expected) == 0);
      }
    }
  }

  if (!readMatch) {
    bootDiag.writeFaulted = true;
    messageOut = "写读回校验不一致，已锁定只读";
    restoreProbeState(false, nowEpoch, "校验不一致", messageOut.c_str());
    return false;
  }

  messageOut = "写读校验通过";
  restoreProbeState(true, nowEpoch, messageOut.c_str(), "");
  return true;
}

String TfCardDriver::csdHexText() const {
  if (!bootDiag.hasCsd) {
    return "none";
  }
  char buf[33];
  for (int i = 0; i < 16; ++i) {
    snprintf(buf + i * 2, 3, "%02X", bootDiag.csd[i]);
  }
  return String(buf);
}

uint32_t TfCardDriver::capacityMb() const {
  uint32_t sectors = bootDiag.sectorCount ? bootDiag.sectorCount : bootDiag.csdSectors;
  return uint32_t((uint64_t(sectors) * 512ULL) / (1024ULL * 1024ULL));
}

String TfCardDriver::errorSummary() const {
  char s0Buf[32];
  snprintf(s0Buf, sizeof(s0Buf), "S0=%04X(%u)", bootDiag.sector0Sig, bootDiag.sector0NonZero);
  if (bootDiag.mounted) {
    return String(bootDiag.writeFaulted ? "RO-FAULT " : "RO mounted ") + String(capacityMb()) +
           "MB files=" + String(bootDiag.rootFileCount) + " " + s0Buf +
           (bootDiag.csdUsedStructFallback ? " (CSD-Struct)" :
            bootDiag.csdUsedCrc7Fallback ? " (CSD-CRC7)" : "");
  }
  const SoftSD::Diagnostic& p = bootDiag.protocol;
  return String(bootDiag.stage) + "/" + bootDiag.error + " (" + p.stage + "/" + p.error +
         ", CMD" + String(p.command) + ", R1=0x" + String(p.response, HEX) +
         ", C59=0x" + String(bootDiag.cmd59R1, HEX) +
         ", R7=0x" + String(bootDiag.cmd8R7, HEX) + ", " + s0Buf +
         ", FAT=" + String(bootDiag.fatResult) + ")";
}

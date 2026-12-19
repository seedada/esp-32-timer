#pragma once
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <stdint.h>

/**
 * 功能：封装原机 8 位并口 ILI9486 屏幕与 GPIO0 背光 PWM 控制，强制保证背光先于屏幕初始化。
 * 参数：引脚与默认亮度来自 board_pins.h。
 * 用法：DisplayDriver display; display.begin(); display.setBrightness(800);
 */
class DisplayDriver {
 public:
  bool begin();
  void setBrightness(uint16_t duty);
  uint16_t brightness() const { return currentDuty_; }
  int16_t width() const { return ready_ ? width_ : 0; }
  int16_t height() const { return ready_ ? height_ : 0; }
  uint8_t rotation() const { return rotation_; }
  bool ready() const { return ready_; }
  TFT_eSPI& tft() { return tft_; }

  /**
   * 功能：绘制硬件自检概览页；长诊断信息分两行展示避免右边截断。
   * 参数：version 固件版本号、networkLine 网络/热点信息、sensorLine 传感器与 I2C 地址、
   *       tfLine1/tfLine2 TF 卡挂载与 CRC 诊断行。
   */
  void renderBootStatus(const char* version,
                        const char* networkLine,
                        const char* sensorLine,
                        const char* tfLine1,
                        const char* tfLine2,
                        const char* tfCsdLine);

  /**
   * 功能：仅局部覆盖刷新传感器实时读数行与运行秒数，不做全屏清屏以防止闪烁。
   * 参数：readingLine 传感器实时值文本、uptimeSeconds 开机运行秒数。
   */
  void updateLiveMetrics(const char* readingLine, uint32_t uptimeSeconds);

 private:
  TFT_eSPI tft_;
  bool ready_ = false;
  uint8_t rotation_ = 3;
  int16_t width_ = 0;
  int16_t height_ = 0;
  uint16_t currentDuty_ = 0;
};

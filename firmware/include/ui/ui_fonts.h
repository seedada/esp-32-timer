#pragma once
#include <stddef.h>
#include <stdint.h>

/**
 * 功能：声明内嵌于固件 .rodata 段的平滑 VLW 字库访问函数（按卡片实际宽度选用，避免溢出）。
 * 参数：无；返回指向 4 字节对齐 VLW 数据首地址的只读指针，供 TFT_eSPI::loadFont 直接读取。
 * 用法：tft.loadFont(ui::kFontClock80()); ... tft.unloadFont();
 */
namespace ui {
const uint8_t* kFontClock80();
size_t kFontClock80Size();

const uint8_t* kFontSub40();
size_t kFontSub40Size();

const uint8_t* kFontUiZh();
size_t kFontUiZhSize();
}  // namespace ui

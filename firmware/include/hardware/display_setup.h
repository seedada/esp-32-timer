#pragma once
#include "board_pins.h"
/**
 * 功能：为所有 TFT_eSPI 编译单元注入原机 8 位并口 ILI9486 配置。
 * 参数：引脚定义统一来源于 board_pins.h；初始化寄存器序列由 tools/ili9486_display.py 校验并应用。
 * 用法：由 platformio.ini 的 -include 参数全局注入，禁止同时引入 TFT_eSPI 默认 User_Setup.h。
 */
#define ILI9486_DRIVER
#define TFT_PARALLEL_8_BIT
#define TFT_D0 CLOCK_TFT_D0
#define TFT_D1 CLOCK_TFT_D1
#define TFT_D2 CLOCK_TFT_D2
#define TFT_D3 CLOCK_TFT_D3
#define TFT_D4 CLOCK_TFT_D4
#define TFT_D5 CLOCK_TFT_D5
#define TFT_D6 CLOCK_TFT_D6
#define TFT_D7 CLOCK_TFT_D7
#define TFT_WR CLOCK_TFT_WR
#define TFT_RD CLOCK_TFT_RD
#define TFT_CS CLOCK_TFT_CS
#define TFT_DC CLOCK_TFT_DC
#define TFT_RST CLOCK_TFT_RST

#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_FONT7
#define SMOOTH_FONT

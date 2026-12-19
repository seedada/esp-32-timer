/*
 * LovyanGFX, Copyright (c) 2020 lovyan03 (https://github.com/lovyan03)
 * FreeBSD License — 完整版权、条件及免责声明见 firmware/licenses/LovyanGFX.txt。
 * https://github.com/lovyan03/LovyanGFX/blob/6b09d5c3bec906ad1b4b736ef5bb0060f097cdf9/src/lgfx/v1/panel/Panel_ILI948x.hpp
 * 移植 Panel_ILI9486::getInitCommands(0)，不引入第二套图形库。
 * 用法：仅由 TFT_eSPI::init() 在软复位及 150ms 等待后展开；方向交给 setRotation()。
 * commandList 首字节为命令数，其后为命令、参数个数及数据；高位表示末尾另附延时（毫秒）。
 */
#if !defined(TFT_PARALLEL_8_BIT) || !defined(ILI9486_DRIVER) || TFT_INIT_DELAY != 0x80
#error "Expected TFT_eSPI ILI9486 8-bit parallel command format"
#endif
{
  static const uint8_t panelInit[] PROGMEM = {
    14,
    0xC0, 2, 0x17, 0x15,
    0xC1, 1, 0x41,
    0xC5, 3, 0x00, 0x12, 0x80,
    0xB1, 1, 0xA0,
    0xB4, 1, 0x02,
    // 本板使用 TFT_eSPI 旋转 3，沿用上游第二参数 0x22 时上下镜像；仅清除 0x20。
    0xB6, 3, 0x02, 0x02, 0x3B,
    0xB7, 1, 0xC6,
    0xF7, 4, 0xA9, 0x51, 0x2C, 0x82,
    0xE0, 15, 0x0F, 0x1F, 0x1C, 0x0C, 0x0F, 0x08, 0x48, 0x98,
              0x37, 0x0A, 0x13, 0x04, 0x11, 0x0D, 0x00,
    0xE1, 15, 0x0F, 0x32, 0x2E, 0x0B, 0x0D, 0x05, 0x47, 0x75,
              0x37, 0x06, 0x10, 0x03, 0x24, 0x20, 0x00,
    0x11, TFT_INIT_DELAY, 120,
    0x38, 0,
    // 上游另行配置色深；本板并口按 RGB565 传输，不能沿用 SPI 的三字节格式。
    0x3A, 1, 0x55,
    0x29, TFT_INIT_DELAY, 100,
  };
  commandList(panelInit);
}

#pragma once
/**
 * 功能：集中定义已验证的原机硬件引脚，并在编译期阻止后续外设配置发生引脚冲突。
 * 参数：未确认物理接线的蜂鸣器与按键保持 -1；通过编译宏覆写时自动触发冲突校验。
 * 用法：由 display_setup.h 及各驱动模块引入，禁止在业务代码中散落硬编码 GPIO 号。
 */
#ifndef CLOCK_HARDWARE_ENABLED
#define CLOCK_HARDWARE_ENABLED 1
#endif

// 320x480 8 位并口 ILI9486 兼容屏幕（旋转 3 为 480x320 横屏）
#define CLOCK_SCREEN_NATIVE_WIDTH 320
#define CLOCK_SCREEN_NATIVE_HEIGHT 480
#define CLOCK_SCREEN_ROTATION 3
#define CLOCK_TFT_D0 12
#define CLOCK_TFT_D1 27
#define CLOCK_TFT_D2 26
#define CLOCK_TFT_D3 25
#define CLOCK_TFT_D4 18
#define CLOCK_TFT_D5 19
#define CLOCK_TFT_D6 23
#define CLOCK_TFT_D7 2
#define CLOCK_TFT_WR 17
// GPIO4 为并口 RD，严禁当作 RST 输出复位脉冲
#define CLOCK_TFT_RD 4
#define CLOCK_TFT_DC 5
// 原厂不通过独立 GPIO 驱动 CS/RST，依赖软件复位命令 0x01
#define CLOCK_TFT_CS -1
#define CLOCK_TFT_RST -1

// 背光 PWM：先于屏幕初始化启动，非反相占空比，默认 1000 / 1023
#define CLOCK_BACKLIGHT_PIN 0
#define CLOCK_BACKLIGHT_CHANNEL 8
#define CLOCK_BACKLIGHT_HZ 1000
#define CLOCK_BACKLIGHT_BITS 10
#define CLOCK_BACKLIGHT_MAX_DUTY 1023
#define CLOCK_BACKLIGHT_DEFAULT_DUTY 1000

// TF 卡软件 SPI：与屏幕 D0(GPIO12) 隔离，不能改用默认 HSPI
#define CLOCK_SD_CS 13
#define CLOCK_SD_SCLK 14
#define CLOCK_SD_MISO 16
#define CLOCK_SD_MOSI 15

// 环境传感器候选 I2C 总线（用于启动期安全探测 BME280 / BMP280 / AHT20）
#define CLOCK_I2C_SDA 21
#define CLOCK_I2C_SCL 22
// 两个原厂应用槽的 DHT 初始化都传入 GPIO32，不属于 I²C 地址扫描范围。
#define CLOCK_DHT_PIN 32

// 蜂鸣器已由原厂 app0 离线反汇编确认固定为 GPIO 33（LEDC 通道 0、2700Hz 无源蜂鸣器），实体按键仍未确认
#ifndef CLOCK_BUZZER_PIN
#define CLOCK_BUZZER_PIN 33
#endif
#define CLOCK_BUZZER_CHANNEL 0
#define CLOCK_BUZZER_BITS 8
#define CLOCK_BUZZER_FREQ_HZ 2700
#ifndef CLOCK_BUTTON_PIN
#define CLOCK_BUTTON_PIN -1
#endif

#ifdef __cplusplus
namespace BoardPins {

/**
 * 功能：判断指定 GPIO 是否已被屏幕、背光或 TF 卡占用。
 * 参数：pin 待检查的 GPIO 编号。
 * 用法：static_assert(!BoardPins::isReservedCorePin(CLOCK_BUZZER_PIN), "...");
 */
constexpr bool isReservedCorePin(int pin) {
  return pin >= 0 && (
      pin == CLOCK_TFT_D0 || pin == CLOCK_TFT_D1 || pin == CLOCK_TFT_D2 ||
      pin == CLOCK_TFT_D3 || pin == CLOCK_TFT_D4 || pin == CLOCK_TFT_D5 ||
      pin == CLOCK_TFT_D6 || pin == CLOCK_TFT_D7 || pin == CLOCK_TFT_WR ||
      pin == CLOCK_TFT_RD || pin == CLOCK_TFT_DC || pin == CLOCK_BACKLIGHT_PIN ||
      pin == CLOCK_SD_CS || pin == CLOCK_SD_SCLK || pin == CLOCK_SD_MISO ||
      pin == CLOCK_SD_MOSI);
}

static_assert(!isReservedCorePin(CLOCK_DHT_PIN) && CLOCK_DHT_PIN != CLOCK_I2C_SDA &&
              CLOCK_DHT_PIN != CLOCK_I2C_SCL && CLOCK_DHT_PIN != CLOCK_BUZZER_PIN &&
              CLOCK_DHT_PIN != CLOCK_BUTTON_PIN, "DHT GPIO conflicts with another peripheral");
static_assert(!isReservedCorePin(CLOCK_I2C_SDA), "I2C SDA conflicts with core display/TF pins");
static_assert(!isReservedCorePin(CLOCK_I2C_SCL), "I2C SCL conflicts with core display/TF pins");
static_assert(CLOCK_I2C_SDA != CLOCK_I2C_SCL, "I2C SDA and SCL cannot share a pin");
static_assert(!isReservedCorePin(CLOCK_BUZZER_PIN), "Buzzer pin conflicts with core pins");
static_assert(!isReservedCorePin(CLOCK_BUTTON_PIN), "Button pin conflicts with core pins");
static_assert(CLOCK_BUZZER_PIN < 0 ||
                  (CLOCK_BUZZER_PIN != CLOCK_I2C_SDA && CLOCK_BUZZER_PIN != CLOCK_I2C_SCL),
              "Buzzer pin conflicts with I2C pins");
static_assert(CLOCK_BUTTON_PIN < 0 ||
                  (CLOCK_BUTTON_PIN != CLOCK_I2C_SDA && CLOCK_BUTTON_PIN != CLOCK_I2C_SCL),
              "Button pin conflicts with I2C pins");
static_assert(CLOCK_BUZZER_PIN < 0 || CLOCK_BUTTON_PIN < 0 || CLOCK_BUZZER_PIN != CLOCK_BUTTON_PIN,
              "Buzzer and button cannot share a pin");
static_assert(CLOCK_BUZZER_CHANNEL != CLOCK_BACKLIGHT_CHANNEL,
              "Buzzer and backlight cannot share an LEDC channel");

}  // namespace BoardPins
#endif

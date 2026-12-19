#pragma once
#include "ui/ui_types.h"

namespace ui {

/**
 * 功能：将配置参数钳制在合法与安全范围内（亮度下限 40 防止用户误设为 0 导致屏幕全黑失联）。
 * 参数：cfg 待规范化的配置结构体。
 */
void sanitizeUiConfig(UiConfig& cfg);

/**
 * 功能：解析当前时刻最终生效的浅色/深色主题（与前端 utils/appearance.ts 保持一致）。
 * 参数：cfg 持久化设置；timeSynced 是否完成 NTP 校时；nowMinutes 当日分钟数 0..1439；
 *       previewActive/previewTheme 是否处于后台临时预览覆盖。
 */
ThemeKind resolveEffectiveTheme(const UiConfig& cfg,
                                bool timeSynced,
                                uint16_t nowMinutes,
                                bool previewActive = false,
                                ThemeKind previewTheme = ThemeKind::Dark);

/**
 * 功能：将 24 小时制小时映射为中文时段标签，供 12 小时制区分凌晨/上午/中午/下午/晚上。
 * 参数：hour 当日小时 0..23。
 */
const char* periodLabelForHour(uint8_t hour);

/**
 * 功能：计算当前应写入 GPIO0 PWM 的背光占空比。
 * 参数：effectiveTheme 当前生效外观；previewActive/previewBrightness 临时预览亮度覆盖。
 */
uint16_t resolveAppliedBrightness(const UiConfig& cfg,
                                  ThemeKind effectiveTheme,
                                  bool previewActive = false,
                                  bool hasPreviewBrightness = false,
                                  uint16_t previewBrightness = kDefaultDayBrightness);

}  // namespace ui

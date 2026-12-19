#pragma once
#include "ui/ui_types.h"

namespace ui {

/**
 * 功能：通过独立 NVS 命名空间 clock_v2_ui 持久化外观与显示设置。
 * 原因：不与原厂或 Wi-Fi 命名空间混用，避免影响原有设备配置数据。
 */
class UiConfigStore {
 public:
  bool load(UiConfig& out) const;
  bool save(const UiConfig& cfg) const;
};

}  // namespace ui

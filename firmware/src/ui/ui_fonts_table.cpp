// 由 firmware/tools/generate_ui_fonts.py 自动生成，请勿手工修改。
#include "ui/ui_fonts.h"

extern "C" {
extern const uint8_t kFontClock80_start[];
extern const uint8_t kFontSub40_start[];
extern const uint8_t kFontUiZh_start[];
}

asm(
  ".section .rodata\n"
  ".balign 4\n"
  ".global kFontClock80_start\n"
  "kFontClock80_start:\n"
  ".incbin \"font_80.vlw\"\n"
  ".previous\n"
);

asm(
  ".section .rodata\n"
  ".balign 4\n"
  ".global kFontSub40_start\n"
  "kFontSub40_start:\n"
  ".incbin \"font_40.vlw\"\n"
  ".previous\n"
);

asm(
  ".section .rodata\n"
  ".balign 4\n"
  ".global kFontUiZh_start\n"
  "kFontUiZh_start:\n"
  ".incbin \"ui_zh.vlw\"\n"
  ".previous\n"
);

namespace ui {
const uint8_t* kFontClock80() { return kFontClock80_start; }
size_t kFontClock80Size() { return 24034U; }
const uint8_t* kFontSub40() { return kFontSub40_start; }
size_t kFontSub40Size() { return 6641U; }
const uint8_t* kFontUiZh() { return kFontUiZh_start; }
size_t kFontUiZhSize() { return 479382U; }
}  // namespace ui

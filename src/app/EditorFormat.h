#pragma once

#include <string>

#include "ui/Theme.h"
#include "ui/Ui.h"

namespace cec {
namespace editor {

// 格式化字符串（printf 风格）。
std::string formatString(const char* fmt, ...);
// 在指定位置绘制格式化文本。
void textf(Ui& ui, int x, int y, Rgba color, int size, const char* fmt, ...);

}  // namespace editor
}  // namespace cec

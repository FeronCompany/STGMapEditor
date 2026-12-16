#pragma once

#include <string>

#include "cec/core/math/Math.h"
#include "cec/core/ui/UiStyle.h"

namespace cec {
namespace editor {

using core::Rgba;
using core::rgba;
using core::toRgba;
using UiStyle = core::UiStyle;

// 主题配色表：所有 UI 颜色集中在这里，新增主题只需在 Theme.cpp 的主题表里追加一项。
using ThemePalette = UiStyle;

struct ThemeInfo {
    std::string id;
    std::string name_zh;
    std::string name_en;
    ThemePalette palette;
};

namespace theme {

// 重新扫描主题配置目录并加载全部 *.theme 配置文件。
void reload();
int count();
const ThemeInfo& info(int index);
const char* id(int index);
const char* name(int index);
int findById(const std::string& id);
int currentIndex();
void setIndex(int index);
const ThemePalette& palette();

}  // namespace theme

}  // namespace editor
}  // namespace cec

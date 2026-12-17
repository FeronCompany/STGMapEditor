#pragma once

// 编辑器复用 core 提供的可分享立即模式 UI 工具集（cec::core::Ui）。
// 用相对路径引用，避免与编辑器自身的 src/ui/Ui.h 同名而自包含。
#include "../../core/include/ui/Ui.h"

namespace cec {
namespace editor {

using Ui = core::Ui;

}  // namespace editor
}  // namespace cec

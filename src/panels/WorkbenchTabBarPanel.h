#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 横向紧凑工作台页签栏（对象化控件树）：主工作台固定不可关闭，其余工作台页签可关闭并显示修改标记。
class WorkbenchTabBarPanel : public core::UiNode {
public:
    explicit WorkbenchTabBarPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorContext& ctx_;
    float scroll_ = 0.0f;
};

}  // namespace editor
}  // namespace cec

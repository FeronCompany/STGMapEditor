#pragma once

#include <string>

#include "math/Math.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 右侧栏「对象浏览列表」子面板：已摆放物体与点光源列表，点击条目即可选中（仅左侧切到对象页签时显示）。
class ObjectListPanel : public core::UiNode {
public:
    explicit ObjectListPanel(EditorContext& ctx);

    // 按给定位置与宽度排布列表，返回占用的高度像素；max_bottom 为可绘制区域下边界。
    int layout(core::Ui& ui, int x, int y, int w, int max_bottom);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    static constexpr int kMaxEntityRows = 64;

    EditorContext& ctx_;
    core::UiHeader* header_objects_ = nullptr;
    core::UiListRow* entity_rows_[kMaxEntityRows] = {};
    core::UiPaint* entity_icons_[kMaxEntityRows] = {};
    core::UiLabel* more_label_ = nullptr;

    // 实体行动态状态
    int entity_kind_[kMaxEntityRows] = {};  // 0=空, 1=物体, 2=光源
    int entity_actor_id_[kMaxEntityRows] = {};
    int entity_light_index_[kMaxEntityRows] = {};
    int entity_icon_cx_[kMaxEntityRows] = {};
    int entity_icon_cy_[kMaxEntityRows] = {};
    core::Vec3 entity_icon_color_[kMaxEntityRows];
    std::string entity_label_storage_[kMaxEntityRows];
};

}  // namespace editor
}  // namespace cec

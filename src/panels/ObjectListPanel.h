#pragma once

#include <string>

#include "math/Math.h"
#include "ui/UiNode.h"

#include "editor/EditorSidebarContext.h"
namespace cec {
namespace editor {


// 左侧 docker 的「对象浏览器」页签：已摆放物体与点光源列表，点击条目即可选中并在右侧参数面板查看参数。
class ObjectListPanel : public core::UiNode {
public:
    explicit ObjectListPanel(EditorSidebarContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;
    void layoutSelf() override;

private:
    static constexpr int kMaxEntityRows = 64;

    EditorSidebarContext ctx_;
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

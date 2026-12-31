#pragma once

#include <functional>
#include <string>
#include <vector>

#include "editor/EditorViewContext.h"
#include "ui/UiNode.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {

struct StaticMeshEditorSession;

// 静态网格体编辑器页签栏节点。
class StaticMeshEditorHeaderView : public core::UiNode {
public:
    StaticMeshEditorHeaderView(EditorViewContext ctx, const StaticMeshEditorSession& session, std::function<void()> on_save,
                               std::function<void()> on_back);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    const StaticMeshEditorSession& session_;
    std::function<void()> on_save_;
    std::function<void()> on_back_;
};

// 静态网格体编辑器预览浮层节点。
class StaticMeshEditorPreviewOverlayView : public core::UiNode {
public:
    StaticMeshEditorPreviewOverlayView(EditorViewContext ctx, const StaticMeshEditorSession& session);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    const StaticMeshEditorSession& session_;
};

// 静态网格体编辑器属性面板节点。
class StaticMeshEditorPropertiesView : public core::UiNode {
public:
    StaticMeshEditorPropertiesView(EditorViewContext ctx, StaticMeshEditorSession& session);

    // 切换资产后重置滚动位置与材质选择缓存。
    void reset();
    // 材质库变化后使下拉候选失效。
    void invalidateMaterialChoices();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h, float scroll);
    void refreshMaterialChoices();
    int findMaterialIndex(const std::string& material_id) const;

    EditorViewContext ctx_;
    StaticMeshEditorSession& session_;
    core::UiScrollView* scroll_view_ = nullptr;
    std::vector<std::string> material_labels_;
    std::vector<std::string> material_ids_;
    std::vector<const char*> material_ptrs_;
    unsigned long long material_choices_revision_ = 0;
    std::vector<int> material_indices_;
    std::vector<std::string> material_synced_ids_;
    int lod_ratio_drag_index_ = -1;
    float lod_ratio_drag_value_ = 0.0f;
};

}  // namespace editor
}  // namespace cec

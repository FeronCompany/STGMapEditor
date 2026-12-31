#pragma once

#include <functional>
#include <string>
#include <vector>

#include "render/Material.h"
#include "editor/EditorViewContext.h"
#include "ui/UiNode.h"
#include "workbench/MaterialEditorSession.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {

class MaterialEditorWorkbench;

// 材质编辑器页签栏节点。
class MaterialEditorHeaderView : public core::UiNode {
public:
    MaterialEditorHeaderView(EditorViewContext ctx, const MaterialEditorSession& session, std::function<void()> on_back);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    const MaterialEditorSession& session_;
    std::function<void()> on_back_;
};

// 材质编辑器属性面板节点。
class MaterialEditorPropertiesView : public core::UiNode {
public:
    MaterialEditorPropertiesView(EditorViewContext ctx, MaterialEditorSession& session, MaterialEditorWorkbench& workbench);

    // 切换材质后重置滚动位置、名称与纹理下拉状态。
    void reset();
    // 材质图或纹理列表变化后使纹理下拉候选失效。
    void invalidateTextureChoices();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h, float scroll);
    void refreshTextureChoices();

    EditorViewContext ctx_;
    MaterialEditorSession& session_;
    MaterialEditorWorkbench& workbench_;
    core::UiScrollView* scroll_view_ = nullptr;
    std::string name_edit_;
    float props_content_height_ = 0.0f;
    std::vector<std::string> texture_choice_items_;
    std::vector<std::string> texture_choice_values_;
    std::vector<const char*> texture_choice_ptrs_;
    bool texture_choices_dirty_ = true;
    int texture_dropdown_selected_ = 0;
    int texture_dropdown_last_index_ = 0;
    int texture_dropdown_node_ = -1;
    std::string texture_dropdown_value_;
    int texture_slot_selected_[core::kMaxMaterialTextures] = {};
    int texture_slot_last_[core::kMaxMaterialTextures] = {};
    std::string texture_slot_value_[core::kMaxMaterialTextures];
};

// 材质编辑器节点图节点。
class MaterialEditorNodeGraphView : public core::UiNode {
public:
    MaterialEditorNodeGraphView(EditorViewContext ctx, MaterialEditorSession& session, MaterialEditorWorkbench& workbench);

    // 返回节点图画布子节点。
    class MaterialEditorNodeGraphCanvasView* canvasView() const { return canvas_view_; }

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    MaterialEditorSession& session_;
    MaterialEditorWorkbench& workbench_;
    class MaterialEditorNodeGraphCanvasView* canvas_view_ = nullptr;
};

// 材质编辑器节点图画布节点：负责裁剪节点、连线与画布内浮层。
class MaterialEditorNodeGraphCanvasView : public core::UiClipNode {
public:
    MaterialEditorNodeGraphCanvasView(EditorViewContext ctx, MaterialEditorSession& session,
                                      MaterialEditorWorkbench& workbench)
        : ctx_(ctx), session_(session), workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;
    void inputSelf(core::Ui& ui) override;

private:
    void handleNodeGraphInput(core::Ui& ui);
    void collectNodeGraphLayout(MaterialEditorSession::NodeGraphLayout* out);

    EditorViewContext ctx_;
    MaterialEditorSession& session_;
    MaterialEditorWorkbench& workbench_;
};

// 材质编辑器预览浮层节点。
class MaterialEditorViewportOverlayView : public core::UiNode {
public:
    explicit MaterialEditorViewportOverlayView(MaterialEditorSession& session) : session_(session) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    MaterialEditorSession& session_;
};

// 材质编辑器左右分隔条节点。
class MaterialEditorSplitterView : public core::UiNode {
public:
    MaterialEditorSplitterView(EditorViewContext ctx, const MaterialEditorSession& session) : ctx_(std::move(ctx)), session_(session) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    const MaterialEditorSession& session_;
};

}  // namespace editor
}  // namespace cec

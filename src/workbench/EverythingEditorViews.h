#pragma once

#include <functional>
#include <string>
#include <vector>

#include "render/ProceduralObject.h"
#include "editor/EditorViewContext.h"
#include "ui/UiNode.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {

struct EverythingEditorSession;

// 万物编辑器页签栏节点。
class EverythingEditorHeaderView : public core::UiNode {
public:
    EverythingEditorHeaderView(EditorViewContext ctx, const EverythingEditorSession& session, std::function<void()> on_save,
                               std::function<void()> on_back);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    const EverythingEditorSession& session_;
    std::function<void()> on_save_;
    std::function<void()> on_back_;
};

// 万物编辑器左侧预设节点。
class EverythingEditorPresetView : public core::UiNode {
public:
    EverythingEditorPresetView(const EverythingEditorSession& session,
                               std::function<void(core::NaturalObjectType)> on_select);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h, float scroll);

    const EverythingEditorSession& session_;
    std::function<void(core::NaturalObjectType)> on_select_;
    core::UiScrollView* scroll_view_ = nullptr;
};

// 万物编辑器预览浮层节点。
class EverythingEditorPreviewOverlayView : public core::UiNode {
public:
    EverythingEditorPreviewOverlayView(EditorViewContext ctx, const EverythingEditorSession& session);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    const EverythingEditorSession& session_;
};

// 万物编辑器属性面板节点。
class EverythingEditorPropertiesView : public core::UiNode {
public:
    EverythingEditorPropertiesView(EditorViewContext ctx, EverythingEditorSession& session, std::function<void()> on_reset,
                                   std::function<void()> on_export);

    // 切换预设或重新载入设置后回到属性顶部。
    void resetScroll();
    // 材质库变化后使下拉候选失效。
    void invalidateMaterialChoices();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h, float scroll);
    void drawFooter(core::Ui& ui);
    void refreshMaterialChoices();
    int findMaterialIndex(const std::string& material_id) const;

    EditorViewContext ctx_;
    EverythingEditorSession& session_;
    std::function<void()> on_reset_;
    std::function<void()> on_export_;
    core::UiScrollView* scroll_view_ = nullptr;
    core::UiNode* footer_view_ = nullptr;
    std::vector<std::string> material_labels_;
    std::vector<std::string> material_ids_;
    std::vector<const char*> material_ptrs_;
    unsigned long long material_choices_revision_ = 0;
    int material_indices_[2] = {0, 0};
    std::string material_synced_ids_[2];
    bool random_dice_pressed_ = false;
    bool dice_tip_active_ = false;
    int dice_tip_x_ = 0;
    int dice_tip_y_ = 0;
};

}  // namespace editor
}  // namespace cec

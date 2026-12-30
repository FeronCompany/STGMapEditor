#pragma once

#include <memory>

#include "ui/UiNode.h"

namespace cec {
namespace core {
class Actor;
}
namespace editor {

struct EditorContext;
class ComponentParamView;
class ObjectBaseParamView;
class ObjectPhysicsParamView;

// 对象参数视图：管理滚动与子视图组合，具体参数由基础、组件、物理视图呈现。
class ObjectParamView : public core::UiClipNode {
public:
    explicit ObjectParamView(EditorContext& ctx);
    ~ObjectParamView() override;

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void finishScroll(core::Ui& ui, int content_end, int scroll_top, int panel_bottom);

    EditorContext& ctx_;
    std::unique_ptr<ObjectBaseParamView> base_view_;
    std::unique_ptr<ComponentParamView> component_view_;
    std::unique_ptr<ObjectPhysicsParamView> physics_view_;
    core::UiButton* class_editor_btn_ = nullptr;
    core::UiButton* delete_btn_ = nullptr;
    float scroll_ = 0.0f;
    int content_height_ = 0;
    int scroll_key_ = -1;
};

}  // namespace editor
}  // namespace cec

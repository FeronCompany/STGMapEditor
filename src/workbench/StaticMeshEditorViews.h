#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class StaticMeshEditorWorkbench;

// 静态网格体编辑器页签栏节点。
class StaticMeshEditorHeaderView : public core::UiNode {
public:
    explicit StaticMeshEditorHeaderView(StaticMeshEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    StaticMeshEditorWorkbench& workbench_;
};

// 静态网格体编辑器预览浮层节点。
class StaticMeshEditorPreviewOverlayView : public core::UiNode {
public:
    explicit StaticMeshEditorPreviewOverlayView(StaticMeshEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    StaticMeshEditorWorkbench& workbench_;
};

// 静态网格体编辑器属性面板节点。
class StaticMeshEditorPropertiesView : public core::UiNode {
public:
    explicit StaticMeshEditorPropertiesView(StaticMeshEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    StaticMeshEditorWorkbench& workbench_;
};

}  // namespace editor
}  // namespace cec

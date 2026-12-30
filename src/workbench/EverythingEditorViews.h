#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class EverythingEditorWorkbench;

// 万物编辑器页签栏节点。
class EverythingEditorHeaderView : public core::UiNode {
public:
    explicit EverythingEditorHeaderView(EverythingEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EverythingEditorWorkbench& workbench_;
};

// 万物编辑器左侧预设节点。
class EverythingEditorPresetView : public core::UiNode {
public:
    explicit EverythingEditorPresetView(EverythingEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EverythingEditorWorkbench& workbench_;
};

// 万物编辑器预览浮层节点。
class EverythingEditorPreviewOverlayView : public core::UiNode {
public:
    explicit EverythingEditorPreviewOverlayView(EverythingEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EverythingEditorWorkbench& workbench_;
};

// 万物编辑器属性面板节点。
class EverythingEditorPropertiesView : public core::UiNode {
public:
    explicit EverythingEditorPropertiesView(EverythingEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EverythingEditorWorkbench& workbench_;
};

}  // namespace editor
}  // namespace cec

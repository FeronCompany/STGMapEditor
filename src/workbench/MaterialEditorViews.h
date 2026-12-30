#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class MaterialEditorWorkbench;

// 材质编辑器页签栏节点。
class MaterialEditorHeaderView : public core::UiNode {
public:
    explicit MaterialEditorHeaderView(MaterialEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    MaterialEditorWorkbench& workbench_;
};

// 材质编辑器属性面板节点。
class MaterialEditorPropertiesView : public core::UiNode {
public:
    explicit MaterialEditorPropertiesView(MaterialEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    MaterialEditorWorkbench& workbench_;
};

// 材质编辑器节点图节点。
class MaterialEditorNodeGraphView : public core::UiNode {
public:
    explicit MaterialEditorNodeGraphView(MaterialEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    MaterialEditorWorkbench& workbench_;
};

// 材质编辑器预览浮层节点。
class MaterialEditorViewportOverlayView : public core::UiNode {
public:
    explicit MaterialEditorViewportOverlayView(MaterialEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    MaterialEditorWorkbench& workbench_;
};

// 材质编辑器左右分隔条节点。
class MaterialEditorSplitterView : public core::UiNode {
public:
    explicit MaterialEditorSplitterView(MaterialEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    MaterialEditorWorkbench& workbench_;
};

}  // namespace editor
}  // namespace cec

#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class ClassEditorWorkbench;

// 类编辑器页签栏节点。
class ClassEditorHeaderView : public core::UiNode {
public:
    explicit ClassEditorHeaderView(ClassEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    ClassEditorWorkbench& workbench_;
};

// 类编辑器组件树节点。
class ClassEditorGraphView : public core::UiNode {
public:
    explicit ClassEditorGraphView(ClassEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    ClassEditorWorkbench& workbench_;
};

// 类编辑器基础参数节点。
class ClassEditorBasicParamsView : public core::UiNode {
public:
    explicit ClassEditorBasicParamsView(ClassEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    ClassEditorWorkbench& workbench_;
};

// 类编辑器组件参数节点。
class ClassEditorComponentParamsView : public core::UiNode {
public:
    explicit ClassEditorComponentParamsView(ClassEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    ClassEditorWorkbench& workbench_;
};

// 类编辑器预览视口边框节点。
class ClassEditorViewportFrameView : public core::UiNode {
public:
    explicit ClassEditorViewportFrameView(ClassEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    ClassEditorWorkbench& workbench_;
};

// 类编辑器右键菜单节点。
class ClassEditorContextMenuView : public core::UiNode {
public:
    explicit ClassEditorContextMenuView(ClassEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    ClassEditorWorkbench& workbench_;
};

}  // namespace editor
}  // namespace cec

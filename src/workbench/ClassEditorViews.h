#pragma once

#include "ui/UiNode.h"
#include "workbench/ClassEditorSession.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {

class ClassEditorWorkbench;
struct EditorContext;

// 类编辑器页签栏节点。
class ClassEditorHeaderView : public core::UiNode {
public:
    ClassEditorHeaderView(EditorContext& ctx, const ClassEditorSession& session, ClassEditorWorkbench& workbench)
        : ctx_(ctx), session_(session), workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorContext& ctx_;
    const ClassEditorSession& session_;
    ClassEditorWorkbench& workbench_;
};

// 类编辑器组件树节点。
class ClassEditorGraphView : public core::UiNode {
public:
    ClassEditorGraphView(EditorContext& ctx, ClassEditorSession& session, ClassEditorWorkbench& workbench)
        : ctx_(ctx), session_(session), workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorContext& ctx_;
    ClassEditorSession& session_;
    ClassEditorWorkbench& workbench_;
};

// 类编辑器基础参数节点。
class ClassEditorBasicParamsView : public core::UiNode {
public:
    ClassEditorBasicParamsView(EditorContext& ctx, ClassEditorSession& session, ClassEditorWorkbench& workbench);

    // 切换类模板或重载后回到基础参数顶部。
    void resetScroll();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h, float scroll);

    EditorContext& ctx_;
    ClassEditorSession& session_;
    ClassEditorWorkbench& workbench_;
    core::UiScrollView* scroll_view_ = nullptr;
};

// 类编辑器组件参数节点。
class ClassEditorComponentParamsView : public core::UiNode {
public:
    ClassEditorComponentParamsView(EditorContext& ctx, ClassEditorSession& session, ClassEditorWorkbench& workbench);

    // 切换组件后回到组件参数顶部。
    void resetScroll();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h, float scroll);
    void drawLockedParams(core::Ui& ui);

    EditorContext& ctx_;
    ClassEditorSession& session_;
    ClassEditorWorkbench& workbench_;
    core::UiScrollView* scroll_view_ = nullptr;
};

// 类编辑器预览视口边框节点。
class ClassEditorViewportFrameView : public core::UiNode {
public:
    ClassEditorViewportFrameView(EditorContext& ctx, ClassEditorSession& session, ClassEditorWorkbench& workbench)
        : ctx_(ctx), session_(session), workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorContext& ctx_;
    ClassEditorSession& session_;
    ClassEditorWorkbench& workbench_;
};

// 类编辑器右键菜单节点。
class ClassEditorContextMenuView : public core::UiNode {
public:
    ClassEditorContextMenuView(EditorContext& ctx, ClassEditorSession& session, ClassEditorWorkbench& workbench)
        : ctx_(ctx), session_(session), workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorContext& ctx_;
    ClassEditorSession& session_;
    ClassEditorWorkbench& workbench_;
};

}  // namespace editor
}  // namespace cec

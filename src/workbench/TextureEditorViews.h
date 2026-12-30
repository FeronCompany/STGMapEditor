#pragma once

#include "ui/UiNode.h"

namespace cec {
namespace editor {

class TextureEditorWorkbench;

// 纹理编辑器页签栏节点。
class TextureEditorHeaderView : public core::UiNode {
public:
    explicit TextureEditorHeaderView(TextureEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    TextureEditorWorkbench& workbench_;
};

// 纹理编辑器参数侧栏节点。
class TextureEditorSideView : public core::UiNode {
public:
    explicit TextureEditorSideView(TextureEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    TextureEditorWorkbench& workbench_;
};

// 纹理编辑器预览区节点。
class TextureEditorPreviewView : public core::UiNode {
public:
    explicit TextureEditorPreviewView(TextureEditorWorkbench& workbench) : workbench_(workbench) {}

protected:
    void drawSelf(core::Ui& ui) override;

private:
    TextureEditorWorkbench& workbench_;
};

}  // namespace editor
}  // namespace cec

#pragma once

#include <functional>
#include <vector>

#include "editor/EditorViewContext.h"
#include "ui/UiNode.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

struct TextureEditorSession;

// 纹理编辑器页签栏节点。
class TextureEditorHeaderView : public core::UiNode {
public:
    TextureEditorHeaderView(EditorViewContext ctx, const TextureEditorSession& session, std::function<void()> on_back,
                            std::function<void()> on_reimport, std::function<void()> on_undo,
                            std::function<void()> on_redo);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    const TextureEditorSession& session_;
    std::function<void()> on_back_;
    std::function<void()> on_reimport_;
    std::function<void()> on_undo_;
    std::function<void()> on_redo_;
};

// 纹理编辑器参数侧栏节点。
class TextureEditorSideView : public core::UiNode {
public:
    TextureEditorSideView(EditorViewContext ctx, TextureEditorSession& session);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    EditorViewContext ctx_;
    TextureEditorSession& session_;
};

// 纹理编辑器预览区节点。
class TextureEditorPreviewView : public core::UiNode {
public:
    TextureEditorPreviewView(EditorViewContext ctx, TextureEditorSession& session);

    // 处理基础颜色裁剪框的输入阶段交互。
    void handleCropInput();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void drawPreviewCard(core::Ui& ui, int x, int y, int w, int h, const char* title, int image_id,
                         const std::vector<unsigned char>& bgra, int preview_w, int preview_h, bool available,
                         const char* empty_text, WorkbenchRect* out_canvas_rect = nullptr);
    void drawBaseCropOverlay(core::Ui& ui, const WorkbenchRect& content_rect);

    EditorViewContext ctx_;
    TextureEditorSession& session_;
    WorkbenchRect base_crop_content_;
};

}  // namespace editor
}  // namespace cec

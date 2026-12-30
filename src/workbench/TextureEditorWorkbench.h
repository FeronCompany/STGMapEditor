#pragma once

#include <string>

#include "render/TextureAsset.h"
#include "workbench/TextureEditorSession.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

struct EditorContext;
class TextureEditorHeaderView;
class TextureEditorSideView;
class TextureEditorPreviewView;

// 纹理编辑器工作台：预览导入后的 .pdtexture、裁剪/缩放、撤销重做、改名并同步下游引用、生成法线/粗糙度贴图。
class TextureEditorWorkbench : public Workbench {
public:
    explicit TextureEditorWorkbench(EditorContext& ctx);
    ~TextureEditorWorkbench() override = default;

    WorkbenchKind kind() const override { return WorkbenchKind::TextureEditor; }
    const char* id() const override { return "texture_editor"; }

    // 打开指定相对路径的纹理资产；成功返回 0。
    int openForTexture(const std::string& relative_path);
    // 打开裁剪模式下尚未保存的导入纹理（非正方形，需手动裁剪为正方形后才能保存）。
    void openForPendingTexture(const std::string& relative_path, core::TextureAssetData data);
    void onActivated() override {}
    void onDeactivated() override {}
    const std::string& texturePath() const { return session_.relative_path_; }
    const std::string& displayName() const { return session_.display_name_; }
    std::string tabTitle() const override { return session_.display_name_; }
    bool modified() const override { return session_.pending_save_; }
    bool renderViewport() override { return true; }

    // 纹理改名后由工作台宿主通知更新当前路径与显示名称。
    void onTexturePathRenamed(const std::string& old_path, const std::string& new_path);
    void layoutWorkbench(int width, int height) override;
    // 磁盘上的纹理内容变化后重新加载（例如重新导入覆盖）。
    void reloadFromDisk();
    void handleInput() override;
    bool undo();
    bool handleUndo() override {
        undo();
        return true;
    }
    bool redo();
    bool canUndo() const { return session_.canUndo(); }
    bool canRedo() const { return session_.canRedo(); }

protected:
    void drawSelf(core::Ui& ui) override;

private:
    TextureEditorSession session_;
    WorkbenchRect header_rect_;
    WorkbenchRect side_rect_;
    WorkbenchRect preview_rect_;
    TextureEditorHeaderView* header_view_ = nullptr;
    TextureEditorSideView* side_view_ = nullptr;
    TextureEditorPreviewView* preview_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec

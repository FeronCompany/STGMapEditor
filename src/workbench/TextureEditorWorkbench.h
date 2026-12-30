#pragma once

#include <string>
#include <vector>

#include "render/TextureAsset.h"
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
    const std::string& texturePath() const { return relative_path_; }
    const std::string& displayName() const { return display_name_; }
    bool modified() const { return pending_save_; }

    // 纹理改名后由工作台宿主通知更新当前路径与显示名称。
    void onTexturePathRenamed(const std::string& old_path, const std::string& new_path);
    void layoutWorkbench(int width, int height) override;
    // 磁盘上的纹理内容变化后重新加载（例如重新导入覆盖）。
    void reloadFromDisk();
    void handleInput() override;
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_stack_.empty(); }
    bool canRedo() const { return !redo_stack_.empty(); }

protected:
    void drawSelf(core::Ui& ui) override;

private:
    friend class TextureEditorHeaderView;
    friend class TextureEditorSideView;
    friend class TextureEditorPreviewView;

    struct EditorSnapshot {
        core::TextureAssetData data;
        std::string relative_path;
        std::string display_name;
        bool pending_save = false;
    };

    void reloadAsset();
    void rebuildPreviews();
    void drawHeader(core::Ui& ui);
    void drawSidePanel(core::Ui& ui);
    void drawPreviews(core::Ui& ui);
    void drawPreviewCard(core::Ui& ui, int x, int y, int w, int h, const char* title, int image_id,
                         const std::vector<unsigned char>& bgra, int preview_w, int preview_h, bool available,
                         const char* empty_text, WorkbenchRect* out_canvas_rect = nullptr);
    void handleBaseCropInteraction(core::Ui& ui, const WorkbenchRect& content_rect);
    void drawBaseCropOverlay(core::Ui& ui, const WorkbenchRect& content_rect);
    void resetCropSelection();
    bool cropSelectionChanged() const;
    bool canSaveSquare() const { return data_.width > 0 && data_.width == data_.height; }
    bool editBlocked() const { return pending_save_ || !canSaveSquare(); }
    bool commitCurrent(const std::string& success_status);

    EditorSnapshot captureSnapshot() const;
    void pushUndoSnapshot();
    void pushRedoSnapshot(EditorSnapshot snapshot);
    void trimHistory(std::vector<EditorSnapshot>* stack);
    static size_t snapshotBytes(const EditorSnapshot& snapshot);
    bool restoreSnapshot(const EditorSnapshot& snapshot);

    EditorContext& ctx_;
    std::string relative_path_;
    std::string display_name_;
    core::TextureAssetData data_;
    bool load_ok_ = false;
    bool pending_save_ = false;
    std::string error_;
    std::string status_;
    std::string name_edit_;
    float normal_strength_ = 1.5f;
    float resize_size_field_ = 64.0f;
    float crop_x0_ = 0.0f;
    float crop_y0_ = 0.0f;
    float crop_x1_ = 0.0f;
    float crop_y1_ = 0.0f;
    int crop_drag_mode_ = 0;
    float crop_drag_start_x_ = 0.0f;
    float crop_drag_start_y_ = 0.0f;
    float crop_drag_snap_x0_ = 0.0f;
    float crop_drag_snap_y0_ = 0.0f;
    float crop_drag_snap_x1_ = 0.0f;
    float crop_drag_snap_y1_ = 0.0f;
    unsigned int preview_version_ = 1;
    std::vector<unsigned char> base_preview_;
    std::vector<unsigned char> normal_preview_;
    std::vector<unsigned char> roughness_preview_;
    int base_w_ = 0;
    int base_h_ = 0;
    int normal_w_ = 0;
    int normal_h_ = 0;
    int roughness_w_ = 0;
    int roughness_h_ = 0;
    std::vector<EditorSnapshot> undo_stack_;
    std::vector<EditorSnapshot> redo_stack_;
    WorkbenchRect header_rect_;
    WorkbenchRect side_rect_;
    WorkbenchRect preview_rect_;
    WorkbenchRect base_crop_content_;
    TextureEditorHeaderView* header_view_ = nullptr;
    TextureEditorSideView* side_view_ = nullptr;
    TextureEditorPreviewView* preview_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec

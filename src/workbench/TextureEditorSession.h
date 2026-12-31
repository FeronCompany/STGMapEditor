#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "render/TextureAsset.h"

namespace cec {
namespace editor {

struct EditorContext;
struct EditorViewContext;

constexpr int kTexturePreviewCanvas = 256;

// 纹理编辑器会话：工作台与其子视图共享的纹理数据、裁剪状态和撤销历史。
struct TextureEditorSession {
    struct EditorSnapshot {
        core::TextureAssetData data;
        std::string relative_path;
        std::string display_name;
        bool pending_save = false;
    };

    // 打开指定相对路径的纹理资产；成功返回 0。
    int openForTexture(const EditorViewContext& ctx, const std::string& relative_path);
    // 打开裁剪模式下尚未保存的导入纹理。
    void openForPendingTexture(const std::string& relative_path, core::TextureAssetData data);
    // 磁盘上的纹理内容变化后重新加载。
    void reloadFromDisk(const EditorViewContext& ctx);
    // 重新读取当前纹理资产并重建预览。
    void reloadAsset(const EditorViewContext& ctx);
    // 重新生成基础颜色/法线/粗糙度预览缓存。
    void rebuildPreviews();
    // 纹理改名后同步当前路径与显示名称。
    void onTexturePathRenamed(const std::string& old_path, const std::string& new_path);
    // 重置正方形裁剪选区。
    void resetCropSelection();
    // 当前裁剪选区是否与完整正方形不同。
    bool cropSelectionChanged() const;
    // 当前纹理是否可保存为正方形。
    bool canSaveSquare() const { return data_.width > 0 && data_.width == data_.height; }
    // 当前是否禁止编辑（待裁剪或不是正方形）。
    bool editBlocked() const { return pending_save_ || !canSaveSquare(); }
    // 将当前纹理提交到资产文件。
    bool commitCurrent(const EditorViewContext& ctx, const std::string& success_status);

    EditorSnapshot captureSnapshot() const;
    void pushUndoSnapshot();
    void pushRedoSnapshot(EditorSnapshot snapshot);
    void trimHistory(std::vector<EditorSnapshot>* stack);
    static size_t snapshotBytes(const EditorSnapshot& snapshot);
    bool restoreSnapshot(const EditorViewContext& ctx, const EditorSnapshot& snapshot);
    bool undo(const EditorViewContext& ctx);
    bool redo(const EditorViewContext& ctx);
    bool canUndo() const { return !undo_stack_.empty(); }
    bool canRedo() const { return !redo_stack_.empty(); }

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
};

}  // namespace editor
}  // namespace cec

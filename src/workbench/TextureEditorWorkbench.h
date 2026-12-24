#pragma once

#include <string>
#include <vector>

#include "render/TextureAsset.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

struct EditorContext;

// 纹理编辑器工作台：预览导入后的 .pdtexture、改名并同步下游引用、自动生成法线/粗糙度贴图。
class TextureEditorWorkbench : public Workbench {
public:
    explicit TextureEditorWorkbench(EditorContext& ctx);
    ~TextureEditorWorkbench() override = default;

    WorkbenchKind kind() const override { return WorkbenchKind::TextureEditor; }
    const char* id() const override { return "texture_editor"; }

    // 打开指定相对路径的纹理资产；成功返回 0。
    int openForTexture(const std::string& relative_path);
    void onActivated() override {}
    void onDeactivated() override {}
    const std::string& texturePath() const { return relative_path_; }
    const std::string& displayName() const { return display_name_; }
    bool modified() const { return false; }

    // 纹理改名后由工作台宿主通知更新当前路径与显示名称。
    void onTexturePathRenamed(const std::string& old_path, const std::string& new_path);
    void layoutWorkbench(int width, int height) override;

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void reloadAsset();
    void drawHeader(core::Ui& ui);
    void drawSidePanel(core::Ui& ui);
    void drawPreviews(core::Ui& ui);
    void drawPreviewCard(core::Ui& ui, int x, int y, int w, int h, const char* title, int image_id,
                         const std::vector<unsigned char>& bgra, int preview_w, int preview_h, bool available,
                         const char* empty_text);

    EditorContext& ctx_;
    std::string relative_path_;
    std::string display_name_;
    core::TextureAssetData data_;
    bool load_ok_ = false;
    std::string error_;
    std::string status_;
    std::string name_edit_;
    float normal_strength_ = 1.5f;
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
    WorkbenchRect header_rect_;
    WorkbenchRect side_rect_;
    WorkbenchRect preview_rect_;
};

}  // namespace editor
}  // namespace cec

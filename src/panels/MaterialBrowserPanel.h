#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "render/Rasterizer.h"
#include "ui/UiNode.h"

namespace cec {
namespace core {
struct Mesh;
}
}

namespace cec {
namespace editor {

struct EditorContext;

// 内容浏览器面板：材质、材质实例、自定义材质节点、纹理、静态网格体、音频、骨骼网格体、骨骼动作八个标签页。
// 各页签列出的项目资产均可通过右键菜单删除；内置资产保持只读。
// 材质页签：内置只读材质与项目材质；左键点击进入材质编辑器，右键可复制/创建实例/删除项目材质。
// 材质实例页签：项目材质实例列表；左键进入实例材质编辑器，右键可删除。
// 自定义材质节点页签：查看已注册的自定义节点类，并通过脚本方式新建或删除项目节点脚本。
// 纹理浏览器页签：浏览已导入的 .pdtexture，左键进入纹理编辑器，右键可删除。
// 网格体浏览器页签：项目网格体与内置图元分两个独立、可折叠、可独立滚动的列表展示；
// 左键应用到当前选中对象的静态网格体组件，项目网格体右键可编辑或删除。
// 骨骼网格体页签：浏览 .pdskel，左键应用到当前对象（必要时转换组件类型），右键可删除。
// 骨骼动作页签：浏览 .pdanim，左键绑定到当前对象的骨骼网格体组件，右键可删除。
// 音频浏览器页签：项目音频与内置音频分两个独立、可折叠的列表展示；项目音频右键可播放、删除或打开音频编辑器。
class MaterialBrowserPanel : public core::UiNode {
public:
    explicit MaterialBrowserPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    struct Row {
        std::string id;
        std::string label;
        std::string tag;
        bool builtin = false;
        int x = 0, y = 0, w = 0, h = 0;
    };

    struct TextureRow {
        std::string relative_path;
        std::string label;
        std::string tag;
    };

    struct MeshRow {
        std::string relative_path;
        std::string label;
        std::string tag;
        bool builtin = false;
        int primitive = 0;
    };

    struct AudioRow {
        std::string relative_path;
        std::string label;
        std::string tag;
        bool builtin = false;
    };

    struct SkeletalMeshRow {
        std::string relative_path;
        std::string label;
        std::string tag;
    };

    struct AnimationRow {
        std::string relative_path;
        std::string label;
        std::string tag;
    };

    struct ThumbnailCache {
        int image_id = 0;
        unsigned long long signature = 0;
        unsigned int version = 0;
        std::vector<unsigned char> bgra;
    };

    void refreshRows();
    void refreshTextureRows();
    void refreshMeshRows();
    void refreshAudioRows();
    void refreshSkeletalMeshRows();
    void refreshAnimationRows();
    bool drawTaggedRow(core::Ui& ui, int id, int x, int y, int w, int h, const std::string& label,
                       const std::string& tag, bool custom, bool active, bool reserve_thumb = false,
                       const ThumbnailCache* thumbnail = nullptr, int label_max_width = 0, bool marquee = false);
    const ThumbnailCache* prepareThumbnail(const std::string& material_id, int* budget);
    const ThumbnailCache* prepareTextureThumbnail(const TextureRow& row, int* budget);
    bool renderMaterialThumbnail(const std::string& material_id, std::vector<unsigned char>* out_bgra);
    void drawMaterialsTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawInstancesTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawCustomNodesTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawTexturesTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawMeshesTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawAudiosTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawSkeletalMeshesTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawAnimationsTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawAudioMenu(core::Ui& ui, int cx, int top, int cw, int bottom);
    void drawMeshMenu(core::Ui& ui, int cx, int top, int cw, int bottom);
    void clearMenus();
    // 绘制单条目资产删除右键菜单；点击删除时返回 true 并通过 out_key 输出目标。
    bool drawAssetDeleteMenu(core::Ui& ui, int cx, int top, int cw, int bottom, const char* label,
                             std::string* out_key);
    void requestDeleteMaterial(const std::string& material_id);
    void requestDeleteTexture(const std::string& relative_path);
    void requestDeleteMesh(const std::string& relative_path);
    void requestDeleteSkeletalMesh(const std::string& relative_path);
    void requestDeleteAnimation(const std::string& relative_path);
    void requestDeleteNode(const std::string& type_key);
    void requestDeleteAudio(const std::string& relative_path);
    void buildNodeBaseOptions();
    bool createCustomNodeScript();

    EditorContext& ctx_;
    unsigned long long seen_revision_ = 0;
    std::vector<Row> rows_;
    std::vector<Row> instance_rows_;
    std::map<std::string, ThumbnailCache> thumbnails_;
    std::map<std::string, int> thumbnail_image_ids_;
    int next_thumbnail_image_id_ = 1;
    std::vector<TextureRow> texture_rows_;
    std::map<std::string, ThumbnailCache> texture_thumbnails_;
    std::map<std::string, int> texture_thumbnail_image_ids_;
    int next_texture_thumbnail_image_id_ = 100000;
    unsigned long long seen_texture_revision_ = 0;
    std::string seen_texture_root_;
    float texture_scroll_ = 0.0f;
    std::vector<MeshRow> project_mesh_rows_;
    std::vector<MeshRow> builtin_mesh_rows_;
    unsigned long long seen_mesh_revision_ = 0;
    std::string seen_mesh_root_;
    bool mesh_project_expanded_ = true;
    bool mesh_builtin_expanded_ = true;
    float project_mesh_scroll_ = 0.0f;
    float builtin_mesh_scroll_ = 0.0f;
    std::vector<SkeletalMeshRow> skeletal_mesh_rows_;
    unsigned long long seen_skeletal_mesh_revision_ = 0;
    std::string seen_skeletal_mesh_root_;
    float skeletal_mesh_scroll_ = 0.0f;
    std::vector<AnimationRow> animation_rows_;
    unsigned long long seen_animation_revision_ = 0;
    std::string seen_animation_root_;
    float animation_scroll_ = 0.0f;
    std::vector<AudioRow> project_audio_rows_;
    std::vector<AudioRow> builtin_audio_rows_;
    unsigned long long seen_audio_revision_ = 0;
    std::string seen_audio_root_;
    bool audio_project_expanded_ = true;
    bool audio_builtin_expanded_ = true;
    float project_audio_scroll_ = 0.0f;
    float builtin_audio_scroll_ = 0.0f;
    std::unique_ptr<core::Rasterizer> thumbnail_rasterizer_;
    core::FrameBuffer thumbnail_frame_;
    const core::Mesh* thumbnail_mesh_ = nullptr;
    std::string menu_material_id_;
    int menu_x_ = 0;
    int menu_y_ = 0;
    int menu_rect_x_ = 0;
    int menu_rect_y_ = 0;
    int menu_rect_w_ = 0;
    int menu_rect_h_ = 0;
    std::string menu_audio_path_;
    int menu_audio_x_ = 0;
    int menu_audio_y_ = 0;
    std::string menu_asset_key_;
    int menu_asset_x_ = 0;
    int menu_asset_y_ = 0;
    float scroll_ = 0.0f;
    float instance_scroll_ = 0.0f;
    int row_pressed_id_ = 0;

    int active_tab_ = 0;  // 0=材质 1=材质实例 2=自定义节点 3=纹理 4=网格体 5=音频 6=骨骼网格体 7=骨骼动作
    // 新建脚本衍生材质节点表单。
    bool node_form_open_ = false;
    std::string node_name_edit_;
    std::string node_display_edit_;
    int node_base_index_ = 0;
    std::vector<std::string> node_base_keys_;
    std::vector<std::string> node_base_labels_;
    std::vector<const char*> node_base_ptrs_;
    std::string selected_node_type_;
    std::string node_status_;
    float node_scroll_ = 0.0f;
};

}  // namespace editor
}  // namespace cec

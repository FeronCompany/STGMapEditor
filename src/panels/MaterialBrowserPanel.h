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

// 材质浏览器面板：分“材质”“材质实例”“自定义材质节点”“纹理浏览器”四个标签页。
// 材质页签：内置只读材质与项目材质；左键点击进入材质编辑器，右键可复制/创建实例/删除。
// 材质实例页签：项目材质实例列表；左键进入实例材质编辑器，右键可删除。
// 自定义材质节点页签：查看已注册的自定义节点类，并可通过脚本方式新建衍生节点类。
// 纹理浏览器页签：浏览已导入的 .pdtexture，左键点击进入对应纹理编辑器工作台。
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

    struct ThumbnailCache {
        int image_id = 0;
        unsigned long long signature = 0;
        unsigned int version = 0;
        std::vector<unsigned char> bgra;
    };

    void refreshRows();
    void refreshTextureRows();
    bool drawTaggedRow(core::Ui& ui, int id, int x, int y, int w, int h, const std::string& label,
                       const std::string& tag, bool custom, bool active, bool reserve_thumb = false,
                       const ThumbnailCache* thumbnail = nullptr);
    const ThumbnailCache* prepareThumbnail(const std::string& material_id, int* budget);
    const ThumbnailCache* prepareTextureThumbnail(const TextureRow& row, int* budget);
    bool renderMaterialThumbnail(const std::string& material_id, std::vector<unsigned char>* out_bgra);
    void drawMaterialsTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawInstancesTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawCustomNodesTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
    void drawTexturesTab(core::Ui& ui, int cx, int cy, int cw, int bottom);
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
    float scroll_ = 0.0f;
    float instance_scroll_ = 0.0f;
    int row_pressed_id_ = 0;

    int active_tab_ = 0;  // 0 = 材质，1 = 材质实例，2 = 自定义材质节点，3 = 纹理浏览器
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

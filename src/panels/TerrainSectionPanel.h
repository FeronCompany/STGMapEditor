#pragma once

#include <string>
#include <vector>

#include "ui/UiNode.h"

#include "editor/EditorLeftSectionContext.h"
namespace cec {
namespace core {
class UiScrollView;
struct TileCoord;
}
namespace editor {

class VegetationBrowserView;

// 地形面板（对象化控件树）：标题、雕刻模式按钮、笔刷滑块、操作按钮、显示开关、材质槽与涂抹、状态文本。
class TerrainSectionPanel : public core::UiNode {
public:
    explicit TerrainSectionPanel(EditorLeftSectionContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;
    void postDraw() override;

private:
    // 滚动内容绘制与排布。
    void drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h, float scroll);
    // 绘制雕刻模式图标。
    void drawSculptIcon(core::Ui& ui, int index, int cx, int cy, core::Rgba color);
    // 当前槽是否使用内置地形材质。
    bool slotUsesTerrainMaterial(int slot) const;
    // 应用地形材质参数（带撤销）。
    void applyTerrainParam(int index, float value);
    // 重建材质下拉条目（内置/项目/实例材质），返回当前选中的材质 id。
    std::string rebuildMaterialItems();
    // 把下拉列表条目 index 对应的材质应用到当前选中的地形材质槽（带撤销与状态提示）。
    void applyMaterialChoice(int index);
    // 把纹理打乱强度应用到当前选中的地形材质槽（带撤销）。
    void applyUvJitter(float jitter);
    // 读取槽位材质显示名；找不到时回退为原始 id。
    std::string materialDisplayName(const std::string& id) const;
    // 当前选中的有效材质槽下标；未选中（-1）或越界时返回 -1。
    int selectedMaterialSlot() const;
    // 绘制地块行右侧的删除图标按钮，返回是否点击。
    bool drawTileDeleteButton(core::Ui& ui, int id, int x, int y, int w, int h, bool available);
    // 请求删除指定地块（弹出风险确认）。
    void requestDeleteTile(const core::TileCoord& tile);

    EditorLeftSectionContext ctx_;
    core::UiScrollView* scroll_view_ = nullptr;
    VegetationBrowserView* vegetation_view_ = nullptr;
    core::UiButton* subtab_terrain_ = nullptr;
    core::UiButton* subtab_vegetation_ = nullptr;
    core::UiHeader* header_ = nullptr;
    core::UiIconButton* sculpt_buttons_[6] = {};
    core::UiSlider* radius_slider_ = nullptr;
    core::UiSlider* strength_slider_ = nullptr;
    core::UiButton* hills_button_ = nullptr;
    core::UiButton* flatten_button_ = nullptr;
    core::UiSeparator* separator_ = nullptr;
    core::UiLabel* cursor_label_ = nullptr;
    core::UiLabel* peak_label_ = nullptr;
    core::UiHeader* tile_header_ = nullptr;
    core::UiLabel* tile_hint_label_ = nullptr;

    // 地形材质槽区：当前槽材质下拉、添加/移除/涂抹按钮、槽列表、槽重命名与提示。
    core::UiHeader* mat_header_ = nullptr;
    core::UiLabel* mat_label_ = nullptr;
    core::UiDropdown* mat_dd_ = nullptr;
    core::UiButton* mat_add_ = nullptr;
    core::UiButton* mat_remove_ = nullptr;
    core::UiButton* mat_erase_brush_ = nullptr;  // 移除绘制：左键涂抹把遮罩还原为默认材质。
    core::UiLabel* mat_name_label_ = nullptr;
    core::UiTextField* mat_name_field_ = nullptr;
    core::UiSlider* mat_uv_jitter_slider_ = nullptr;
    core::UiLabel* mat_hint_ = nullptr;
    // 内置地形材质参数：雪线、过渡、陡峭阈值、悬崖过渡与细节强度。
    core::UiHeader* mat_params_header_ = nullptr;
    core::UiSlider* mat_param_sliders_[5] = {};
    core::UiLabel* mat_params_hint_ = nullptr;
    float mat_param_values_[5] = {};
    float mat_param_synced_[5] = {};
    int mat_param_slot_ = -2;
    bool mat_param_dragging_ = false;
    static constexpr int kMaxSlotRows = 8;
    core::UiListRow* mat_slot_rows_[kMaxSlotRows] = {};
    std::string mat_name_edit_;
    std::string mat_name_synced_;
    int mat_name_slot_ = -1;
    // 当前选中槽的纹理打乱强度（0..1），与槽参数 "uv_jitter" 同步。
    float mat_uv_jitter_ = 0.0f;
    float mat_uv_jitter_synced_ = -1.0f;
    int mat_uv_jitter_slot_ = -1;
    bool mat_uv_jitter_dragging_ = false;
    std::vector<std::string> mat_item_labels_;
    std::vector<std::string> mat_item_ids_;
    std::vector<const char*> mat_item_ptrs_;
    int mat_index_ = -1;
    std::string mat_sync_slot_material_;
    int mat_sync_slot_ = -2;
    unsigned long long mat_list_revision_ = 0;
};

}  // namespace editor
}  // namespace cec

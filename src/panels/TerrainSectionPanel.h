#pragma once

#include <string>
#include <vector>

#include "ui/UiNode.h"

#include "editor/EditorLeftSectionContext.h"
namespace cec {
namespace editor {


// 地形面板（对象化控件树）：标题、雕刻模式按钮、笔刷滑块、操作按钮、显示开关、材质槽与涂抹、状态文本。
class TerrainSectionPanel : public core::UiNode {
public:
    explicit TerrainSectionPanel(EditorLeftSectionContext ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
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

    EditorLeftSectionContext ctx_;
    core::UiHeader* header_ = nullptr;
    core::UiButton* sculpt_buttons_[5] = {};
    core::UiSlider* radius_slider_ = nullptr;
    core::UiSlider* strength_slider_ = nullptr;
    core::UiButton* hills_button_ = nullptr;
    core::UiButton* flatten_button_ = nullptr;
    core::UiButton* undo_button_ = nullptr;
    core::UiCheckbox* show_regions_box_ = nullptr;
    core::UiCheckbox* show_contours_box_ = nullptr;
    core::UiCheckbox* antialias_box_ = nullptr;
    core::UiSeparator* separator_ = nullptr;
    core::UiLabel* cursor_label_ = nullptr;
    core::UiLabel* peak_label_ = nullptr;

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

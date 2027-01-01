#pragma once

namespace cec {
namespace editor {

// 统一 UI 控件 ID 分配器：按视图/面板划分互不重叠的区间，避免硬编码数字散落各处。
struct UiIdRange {
    int base = 0;
    // 范围内的第 slot 个固定控件（按钮、输入框、下拉框、菜单项等）。
    constexpr int control(int slot) const { return base + slot; }
    // 列表中的第 index 行。
    constexpr int row(int index) const { return base + 100 + index; }
    // 双列表中第二段列表的第 index 行。
    constexpr int secondaryRow(int index) const { return base + 10000 + index; }
    // 动态表格：第 row 组、第 slot 列的稳定 ID。
    constexpr int grid(int row_index, int slot, int columns = 512) const { return base + row_index * columns + slot; }
};

namespace ui_id_ranges {
// 视口悬浮控件。
constexpr UiIdRange kCanvasOverlay{2400000};
// 类编辑器各分组。
constexpr UiIdRange kClassHeader{2010000};
constexpr UiIdRange kClassGraphRow{2020000};
constexpr UiIdRange kClassSearchResult{2021000};
constexpr UiIdRange kClassBasic{2030000};
constexpr UiIdRange kClassMesh{2040000};
constexpr UiIdRange kClassComponent{2050000};
// 主界面对象面板的类右键菜单。
constexpr UiIdRange kObjectSectionMenu{2070000};
// 材质编辑器节点图与实例暴露参数。
constexpr UiIdRange kMaterialEditor{2130000};
constexpr UiIdRange kMaterialExposedParam{2110000};
// 内容浏览器页签壳与八个资产视图。
constexpr UiIdRange kAssetTabShell{2140000};
constexpr UiIdRange kAssetMaterial{2141000};
constexpr UiIdRange kAssetMaterialInstance{2142000};
constexpr UiIdRange kAssetCustomNode{2143000};
constexpr UiIdRange kAssetTexture{2144000};
constexpr UiIdRange kAssetMesh{2145000};
constexpr UiIdRange kAssetAudio{2146000};
constexpr UiIdRange kAssetSkeletalMesh{2147000};
constexpr UiIdRange kAssetAnimation{2148000};
constexpr int kAssetSharedDeleteMenu = kAssetTabShell.control(30);
// 万物编辑器、静态网格体编辑器、音频编辑器、纹理编辑器、组件参数面板。
constexpr UiIdRange kEverythingEditor{2150000};
constexpr UiIdRange kStaticMeshEditor{2160000};
constexpr UiIdRange kAudioEditor{2170000};
constexpr UiIdRange kTextureEditor{2180000};
constexpr UiIdRange kTextureEditorPreview{2660000};
constexpr UiIdRange kComponentParam{2190000};
// 主界面左侧 docker 页签、工作台页签栏、对话框预览图。
constexpr UiIdRange kLeftDockTabs{2300000};
constexpr UiIdRange kWorkbenchTabBar{2500000};
constexpr UiIdRange kDialogPanels{2670000};
// 地形面板的地块列表与删除按钮。
constexpr UiIdRange kTerrainPanel{2700000};
}  // namespace ui_id_ranges

}  // namespace editor
}  // namespace cec

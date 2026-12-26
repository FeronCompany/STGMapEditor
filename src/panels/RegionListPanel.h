#pragma once

#include <string>

#include "math/Math.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;

// 右侧栏「行政区列表」子面板：行政区名称、色块与面积（仅左侧切到行政区页签时显示）。
class RegionListPanel : public core::UiNode {
public:
    explicit RegionListPanel(EditorContext& ctx);

    // 按给定位置与宽度排布列表，返回占用的高度像素；max_bottom 为可绘制区域下边界。
    int layout(core::Ui& ui, int x, int y, int w, int max_bottom);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    static constexpr int kMaxRegionRows = 32;

    EditorContext& ctx_;
    core::UiHeader* header_regions_ = nullptr;
    core::UiColorBlock* region_swatches_[kMaxRegionRows] = {};
    core::UiLabel* region_names_[kMaxRegionRows] = {};
    core::UiLabel* region_areas_[kMaxRegionRows] = {};

    // 行政区行动态状态
    core::Vec3 region_color_[kMaxRegionRows];
    std::string region_name_storage_[kMaxRegionRows];
    std::string region_area_storage_[kMaxRegionRows];
};

}  // namespace editor
}  // namespace cec

#include "panels/RightPanelPanel.h"
#include "editor/EditorContext.h"
#include "editor/EditorPorts.h"

#include <algorithm>
#include <memory>

#include "editor/EditorSidebarContext.h"
#include "editor/EditorTypes.h"
#include "editor/ToolState.h"
#include "editor/DockState.h"
#include "panels/MapOverviewPanel.h"
#include "panels/RegionListPanel.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

RightPanelPanel::RightPanelPanel(EditorSidebarContext ctx, std::unique_ptr<ParamPanel> param_panel) : ctx_(ctx) {
    expand_btn_ = static_cast<core::UiArrowButton*>(addChild(std::make_unique<core::UiArrowButton>(true)));
    expand_btn_->setOnClick([this]() { ctx_.dock.right_panel_collapsed_ = false; });
    collapse_btn_ = static_cast<core::UiArrowButton*>(addChild(std::make_unique<core::UiArrowButton>(false)));
    collapse_btn_->setOnClick([this]() { ctx_.dock.right_panel_collapsed_ = true; });

    content_group_ = addChild(std::make_unique<core::UiGroupNode>());

    // 子面板坐标均为屏幕绝对坐标，由本容器在 layoutSelf 中统一排版。
    map_overview_ = static_cast<MapOverviewPanel*>(content_group_->addChild(std::make_unique<MapOverviewPanel>(ctx_)));
    header_param_ = static_cast<core::UiHeader*>(content_group_->addChild(std::make_unique<core::UiHeader>("")));
    param_panel_ = static_cast<ParamPanel*>(content_group_->addChild(std::move(param_panel)));
    region_list_ = static_cast<RegionListPanel*>(content_group_->addChild(std::make_unique<RegionListPanel>(ctx_)));

    sep3_ = static_cast<core::UiSeparator*>(content_group_->addChild(std::make_unique<core::UiSeparator>()));
    header_tips_ = static_cast<core::UiHeader*>(content_group_->addChild(std::make_unique<core::UiHeader>("")));
    for (int i = 0; i < 7; ++i) {
        tip_labels_[i] = static_cast<core::UiLabel*>(content_group_->addChild(std::make_unique<core::UiLabel>("", 12)));
    }
}

RightPanelPanel::RightPanelPanel(EditorContext& ctx)
    : RightPanelPanel(EditorSidebarContext(ctx), std::make_unique<ParamPanel>(EditorParamContext(ctx))) {}

void RightPanelPanel::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.panel(rx, ry, rw, rh);
}

void RightPanelPanel::layoutSelf() {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    const bool collapsed = ctx_.dock.right_panel_collapsed_;
    expand_btn_->visible = collapsed;
    collapse_btn_->visible = !collapsed;
    content_group_->visible = !collapsed;
    if (collapsed) {
        expand_btn_->setBounds(rx + 3, ry + 8, rw - 6, 22);
        expand_btn_->setPointLeft(true);
        return;
    }
    expand_btn_->setBounds(rx + 3, ry + 8, rw - 6, 22);
    collapse_btn_->setBounds(rx + rw - 14 - 26, ry + 8, 26, 22);
    collapse_btn_->setPointLeft(false);

    const int cx = rx + 14;
    const int cw = rw - 28;
    const int help_y = ry + rh - 132;
    const int content_bottom = help_y - 12;

    // 地图综合面板：固定显示。
    int cy = ry + 12;
    map_overview_->setBounds(cx, cy, cw, map_overview_->preferredHeight());
    cy += map_overview_->preferredHeight();

    // 参数面板固定在右侧栏；切到行政区页签时在下方保留行政区列表。
    const int active_dock = ctx_.dock.active_dock_panel_;
    const bool show_regions = active_dock == static_cast<int>(ToolMode::Region) &&
                              ctx_.dock.dock_open_[static_cast<int>(ToolMode::Region)];
    region_list_->visible = show_regions;
    header_param_->visible = true;
    header_param_->setBounds(cx, cy, cw, 0);
    header_param_->setText(tr(Str::ParamPanelTitle));
    cy += 20;
    int param_bottom = content_bottom;
    if (show_regions) {
        const int region_h = std::clamp((content_bottom - cy) / 3, 48, 132);
        param_bottom = std::max(cy, content_bottom - region_h - 8);
        region_list_->setBounds(cx, param_bottom + 8, cw, region_h);
    } else {
        region_list_->setBounds(cx, cy, cw, content_bottom - cy);
    }
    param_panel_->visible = param_bottom > cy;
    param_panel_->setBounds(cx, cy, cw, std::max(0, param_bottom - cy));

    // 操作提示：固定显示在右下方。
    sep3_->setBounds(cx, help_y - 12, cw, 1);
    header_tips_->setBounds(cx, help_y, cw, 0);
    header_tips_->setText(tr(Str::HeaderTips));
    int ty = help_y + 20;
    const Str tips[] = {Str::TipOrbit, Str::TipPan, Str::TipZoom, Str::TipTool,
                        Str::TipBrush, Str::TipSave, Str::TipDelete};
    for (int i = 0; i < 7; ++i) {
        tip_labels_[i]->setBounds(cx, ty, cw, 0);
        tip_labels_[i]->setText(tr(tips[i]));
        tip_labels_[i]->setColorOverride(true, theme::palette().text_dim);
        ty += 16;
    }
}

}  // namespace editor
}  // namespace cec

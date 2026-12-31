#include "panels/ParamPanel.h"

#include <memory>

#include "editor/EditorParamContext.h"
#include "editor/EditorPorts.h"
#include "editor/EditorDocument.h"
#include "editor/SelectionState.h"
#include "editor/ToolState.h"
#include "panels/LightSectionPanel.h"
#include "panels/ObjectParamView.h"
#include "panels/RegionParamView.h"
#include "ui/Theme.h"

namespace cec {
namespace editor {

ParamPanel::ParamPanel(EditorParamContext ctx) : ctx_(ctx) {
    empty_hint_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    light_panel_ = static_cast<LightSectionPanel*>(addChild(std::make_unique<LightSectionPanel>(ctx_)));
    object_view_ = static_cast<ObjectParamView*>(addChild(std::make_unique<ObjectParamView>(ctx_)));
    region_view_ = static_cast<RegionParamView*>(addChild(std::make_unique<RegionParamView>(ctx_)));
    light_panel_->visible = false;
    object_view_->visible = false;
    region_view_->visible = false;
    empty_hint_->visible = false;
}

ParamPanel::Mode ParamPanel::currentMode() const {
    const bool light_ctx = ctx_.selection.sun_selected_ || ctx_.selection.sky_selected_ ||
                           ctx_.selection.selected_light_ >= 0 || ctx_.tool.object_category_ == ObjectCategory::Light;
    if (ctx_.tool.tool_ == ToolMode::Region && ctx_.tool.active_region_id_ != 0) return Mode::Region;
    if (light_ctx) return Mode::Light;
    if (ctx_.document.world_.findActor(ctx_.selection.selected_object_id_) != nullptr) return Mode::Object;
    return Mode::Empty;
}

void ParamPanel::layoutSelf() {
    const Mode mode = currentMode();
    empty_hint_->visible = mode == Mode::Empty;
    light_panel_->visible = mode == Mode::Light;
    object_view_->visible = mode == Mode::Object;
    region_view_->visible = mode == Mode::Region;
    if (mode == Mode::Light) light_panel_->setBounds(x(), y(), width(), height());
    if (mode == Mode::Object) object_view_->setBounds(x(), y(), width(), height());
    if (mode == Mode::Region) region_view_->setBounds(x(), y(), width(), height());
    if (mode == Mode::Empty) {
        empty_hint_->setBounds(x(), y() + 4, width(), 20);
        empty_hint_->setText(tr(Str::ParamPanelEmptyHint));
        empty_hint_->setColorOverride(true, theme::palette().text_dim);
    }
}

void ParamPanel::drawSelf(core::Ui& ui) {
    (void)ui;
}

}  // namespace editor
}  // namespace cec

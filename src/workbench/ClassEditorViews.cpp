#include "workbench/ClassEditorViews.h"

#include "workbench/ClassEditorWorkbench.h"

namespace cec {
namespace editor {

void ClassEditorHeaderView::drawSelf(core::Ui& ui) {
    workbench_.drawHeaderBar(ui, workbench_.header_rect_);
}

void ClassEditorGraphView::drawSelf(core::Ui& ui) {
    workbench_.drawComponentGraph(ui, workbench_.graph_rect_);
}

void ClassEditorBasicParamsView::drawSelf(core::Ui& ui) {
    workbench_.drawBasicParams(ui, workbench_.basic_rect_);
}

void ClassEditorComponentParamsView::drawSelf(core::Ui& ui) {
    if (workbench_.selected_component_ && workbench_.component_rect_.w > 0 && workbench_.component_rect_.h > 0) {
        workbench_.drawComponentParams(ui, workbench_.component_rect_);
    }
}

void ClassEditorViewportFrameView::drawSelf(core::Ui& ui) {
    workbench_.drawViewportFrame(ui, workbench_.viewport_rect_);
}

void ClassEditorContextMenuView::drawSelf(core::Ui& ui) { workbench_.drawContextMenu(ui); }

}  // namespace editor
}  // namespace cec

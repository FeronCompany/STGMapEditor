#include "workbench/MaterialEditorViews.h"

#include <memory>

#include "workbench/MaterialEditorWorkbench.h"

namespace cec {
namespace editor {

void MaterialEditorHeaderView::drawSelf(core::Ui& ui) { workbench_.drawHeader(ui); }

void MaterialEditorPropertiesView::drawSelf(core::Ui& ui) { workbench_.drawProperties(ui); }

MaterialEditorNodeGraphView::MaterialEditorNodeGraphView(MaterialEditorWorkbench& workbench) : workbench_(workbench) {
    canvas_view_ = static_cast<MaterialEditorNodeGraphCanvasView*>(
        addChild(std::make_unique<MaterialEditorNodeGraphCanvasView>(workbench)));
}

void MaterialEditorNodeGraphView::drawSelf(core::Ui& ui) { workbench_.drawNodeGraph(ui); }

void MaterialEditorNodeGraphCanvasView::drawSelf(core::Ui& ui) { workbench_.drawNodeGraphCanvas(ui); }

void MaterialEditorNodeGraphCanvasView::inputSelf(core::Ui& ui) {
    workbench_.handleNodeGraphInput(ui);
    drawSelf(ui);
}

void MaterialEditorViewportOverlayView::drawSelf(core::Ui& ui) { workbench_.drawViewportOverlay(ui); }

void MaterialEditorSplitterView::drawSelf(core::Ui& ui) { workbench_.drawSplitter(ui); }

}  // namespace editor
}  // namespace cec

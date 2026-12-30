#include "workbench/MaterialEditorViews.h"

#include "workbench/MaterialEditorWorkbench.h"

namespace cec {
namespace editor {

void MaterialEditorHeaderView::drawSelf(core::Ui& ui) { workbench_.drawHeader(ui); }

void MaterialEditorPropertiesView::drawSelf(core::Ui& ui) { workbench_.drawProperties(ui); }

void MaterialEditorNodeGraphView::drawSelf(core::Ui& ui) { workbench_.drawNodeGraph(ui); }

void MaterialEditorViewportOverlayView::drawSelf(core::Ui& ui) { workbench_.drawViewportOverlay(ui); }

void MaterialEditorSplitterView::drawSelf(core::Ui& ui) { workbench_.drawSplitter(ui); }

}  // namespace editor
}  // namespace cec

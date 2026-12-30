#include "workbench/StaticMeshEditorViews.h"

#include "workbench/StaticMeshEditorWorkbench.h"

namespace cec {
namespace editor {

void StaticMeshEditorHeaderView::drawSelf(core::Ui& ui) { workbench_.drawHeader(ui); }

void StaticMeshEditorPreviewOverlayView::drawSelf(core::Ui& ui) { workbench_.drawPreviewOverlay(ui); }

void StaticMeshEditorPropertiesView::drawSelf(core::Ui& ui) { workbench_.drawProperties(ui); }

}  // namespace editor
}  // namespace cec

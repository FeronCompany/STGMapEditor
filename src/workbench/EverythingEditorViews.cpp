#include "workbench/EverythingEditorViews.h"

#include "workbench/EverythingEditorWorkbench.h"

namespace cec {
namespace editor {

void EverythingEditorHeaderView::drawSelf(core::Ui& ui) { workbench_.drawHeader(ui); }

void EverythingEditorPresetView::drawSelf(core::Ui& ui) { workbench_.drawPresetPanel(ui); }

void EverythingEditorPreviewOverlayView::drawSelf(core::Ui& ui) { workbench_.drawPreviewOverlay(ui); }

void EverythingEditorPropertiesView::drawSelf(core::Ui& ui) { workbench_.drawProperties(ui); }

}  // namespace editor
}  // namespace cec

#include "workbench/AudioEditorViews.h"

#include "workbench/AudioEditorWorkbench.h"

namespace cec {
namespace editor {

void AudioEditorHeaderView::drawSelf(core::Ui& ui) { workbench_.drawHeader(ui); }

void AudioEditorSideView::drawSelf(core::Ui& ui) { workbench_.drawSidePanel(ui); }

void AudioEditorMainView::drawSelf(core::Ui& ui) { workbench_.drawMainPanel(ui); }

}  // namespace editor
}  // namespace cec

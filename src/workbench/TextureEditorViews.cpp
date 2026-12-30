#include "workbench/TextureEditorViews.h"

#include "workbench/TextureEditorWorkbench.h"

namespace cec {
namespace editor {

void TextureEditorHeaderView::drawSelf(core::Ui& ui) { workbench_.drawHeader(ui); }

void TextureEditorSideView::drawSelf(core::Ui& ui) { workbench_.drawSidePanel(ui); }

void TextureEditorPreviewView::drawSelf(core::Ui& ui) { workbench_.drawPreviews(ui); }

}  // namespace editor
}  // namespace cec

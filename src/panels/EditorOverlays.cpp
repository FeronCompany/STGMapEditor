#include "app/EditorApp.h"

#include "ui/ViewportWidgets.h"

namespace cec {
namespace editor {

void EditorApp::drawAxisIndicator() {
    if (canvas_.w < 220 || canvas_.h < 220) return;
    drawViewportAxisIndicator(ui_, camera_.view(), axisMode(), canvas_.x + 60, canvas_.y + canvas_.h - 104, 48, 26.0f,
                              34.0f);
}

}  // namespace editor
}  // namespace cec

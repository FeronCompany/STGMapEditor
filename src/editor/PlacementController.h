#pragma once

#include <optional>
#include "editor/PlacementState.h"

namespace cec {
namespace editor {
  class DockState;
  class EditorDocument;
  class EditorHistory;
  class InteractionController;
  class ViewportOverlayRenderer;
  class SelectionState;
  class EditorStatus;
  class SunSkyController;
  class ToolState;

struct EditorContext;

// 放置控制器：在 PlacementState 之上负责放置提交与取消。
class PlacementController : public PlacementState {
public:
    void bindContext(EditorContext& ctx);
    // 当前悬停位置是否有待放置项；返回是否消费了本次点击。
    bool placeAtHover(int hover_object_kind, bool hover_valid);
    // 取消放置模式并清空待放置项。
    void cancelPlacement();

private:
    struct Context {
        DockState& dock;
        EditorDocument& document;
        EditorHistory& history;
        InteractionController& interaction;
        ViewportOverlayRenderer& overlay;
        SelectionState& selection;
        EditorStatus& status;
        SunSkyController& sun_sky;
        ToolState& tool;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec
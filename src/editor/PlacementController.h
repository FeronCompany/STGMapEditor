#pragma once

#include "editor/PlacementState.h"

namespace cec {
namespace editor {

struct EditorContext;

// 放置控制器：在 PlacementState 之上负责放置提交与取消。
class PlacementController : public PlacementState {
public:
    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }
    // 当前悬停位置是否有待放置项；返回是否消费了本次点击。
    bool placeAtHover(int hover_object_kind, bool hover_valid);
    // 取消放置模式并清空待放置项。
    void cancelPlacement();

private:
    EditorContext* ctx_ = nullptr;
};

}  // namespace editor
}  // namespace cec
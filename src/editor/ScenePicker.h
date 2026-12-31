#pragma once

#include <optional>
#include "math/Math.h"

namespace cec {
namespace editor {
  class EditorDocument;
  struct EditorLayout;
  struct EditorViewState;

struct EditorContext;

// 场景拾取与屏幕投影：仅依赖世界、相机与画布矩形。
class ScenePicker {
public:
    void bindContext(EditorContext& ctx);
    bool projectToCanvas(const core::Vec3& world, float* out_x, float* out_y) const;
    bool pickLight(int canvas_x, int canvas_y, int* out_light_index) const;
    bool pickObject(int canvas_x, int canvas_y, int* out_object_id) const;
    int pickHoverObject(int canvas_x, int canvas_y) const;

private:
    // 编辑器视口相机图标的屏幕空间拾取，返回命中的相机 Actor id（无命中返回 0）。
    int pickCameraIcon(int canvas_x, int canvas_y) const;
    // 编辑器视口喇叭图标的屏幕空间拾取，返回命中的音源 Actor id（无命中返回 0）。
    int pickSoundSourceIcon(int canvas_x, int canvas_y) const;

    struct Context {
        EditorDocument& document;
        EditorLayout& layout;
        EditorViewState& view;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec

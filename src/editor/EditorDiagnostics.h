#pragma once

namespace cec {
namespace core {
  struct InputState;
}
}

#include <optional>
#include <string>

namespace cec {
namespace editor {
  class EditorSession;
  class EditorStatus;
  struct EditorViewState;

struct EditorContext;

// 编辑器诊断导出：渲染统计 CSV 与截图 PNG。
class EditorDiagnostics {
public:
    void bindContext(EditorContext& ctx);
    void exportRenderStats();
    void exportScreenshot(const std::string& path);

private:
    struct Context {
        EditorSession& session;
        EditorStatus& status;
        EditorViewState& view;
        core::Win32Window& window;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
};

}  // namespace editor
}  // namespace cec
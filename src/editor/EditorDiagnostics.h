#pragma once

#include <string>

namespace cec {
namespace editor {

struct EditorContext;

// 编辑器诊断导出：渲染统计 CSV 与截图 PNG。
class EditorDiagnostics {
public:
    void bindContext(EditorContext& ctx) { ctx_ = &ctx; }
    void exportRenderStats();
    void exportScreenshot(const std::string& path);

private:
    EditorContext* ctx_ = nullptr;
};

}  // namespace editor
}  // namespace cec
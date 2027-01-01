#pragma once

#include <string>

#include "math/Math.h"
#include "scene/RegionMap.h"

namespace cec {
namespace editor {

struct EditorParamContext;

// 行政区编辑命令：校验并应用名称、颜色和删除，供参数视图转发操作。
class RegionEditCommands {
public:
    explicit RegionEditCommands(EditorParamContext& ctx) : ctx_(ctx) {}

    bool renameActiveRegion(const std::string& name);
    void setActiveRegionColor(const core::Vec3& rgb);
    void setActiveRegionGroup(int group_id);
    void deleteActiveRegion();

private:
    core::RegionInfo* activeRegion();
    EditorParamContext& ctx_;
};

}  // namespace editor
}  // namespace cec

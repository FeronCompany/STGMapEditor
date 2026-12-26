#pragma once

#include <filesystem>
#include <string>

#include "scene/Project.h"

namespace cec {
namespace editor {
namespace detail_editorproject {

std::string trimText(const std::string& text);
std::string toPascalCase(const std::string& name);
std::string sanitizePackageFileName(const std::string& name);
bool copyPackageFile(const std::filesystem::path& src, const std::filesystem::path& dst, std::string* error);
bool copyPackageDirectory(const std::filesystem::path& src, const std::filesystem::path& dst, std::string* error);
// 地图脚本文件管理（mapScriptPathFor / ensureMapScriptFile / removeMapScriptFile / renameMapScriptFile）
// 已统一放在 core/script/MapScript.h，由编辑器与运行时共用。
std::filesystem::path resolvePackagedRuntimeModule(const std::filesystem::path& project_dir,
                                                   const core::Project& project, const std::string& project_stem);

}  // namespace detail_editorproject
}  // namespace editor
}  // namespace cec
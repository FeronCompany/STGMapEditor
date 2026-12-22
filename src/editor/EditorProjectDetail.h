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
std::filesystem::path mapScriptPathFor(const std::filesystem::path& project_dir, const core::Project& project,
                                       const core::ProjectMap& map);
bool ensureMapScriptFile(const std::filesystem::path& project_dir, const core::Project& project,
                         const core::ProjectMap& map, std::string* error);
void removeMapScriptFile(const std::filesystem::path& project_dir, const core::Project& project,
                         const core::ProjectMap& map);
std::filesystem::path resolvePackagedRuntimeModule(const std::filesystem::path& project_dir,
                                                   const core::Project& project, const std::string& project_stem);

}  // namespace detail_editorproject
}  // namespace editor
}  // namespace cec
#pragma once

#include <filesystem>
#include <string>

namespace cec {
namespace editor {

// 生成/补齐项目目录结构、CMakeLists.txt、InitEnv.bat、.gitignore 与示例源码骨架（不覆盖已有文件）。
bool ensureProjectLayout(const std::filesystem::path& project_dir, const std::string& project_name,
                         std::string* out_error);

// 将类名转换为 snake_case 类型键 / 目标名。
std::string projectTypeKeyFromName(const std::string& class_name);
// 生成并写入项目动态库入口源文件（若不存在）。
bool ensureProjectModuleEntry(const std::filesystem::path& project_dir, std::string* out_error);

// 默认内核 SDK 目录。
const char* defaultCoreSdkDir();

}  // namespace editor
}  // namespace cec

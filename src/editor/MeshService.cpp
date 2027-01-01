#include "editor/MeshService.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "diagnostics/Log.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "i18n/I18n.h"
#include "render/FbxReader.h"
#include "render/GlbReader.h"
#include "render/SkeletalAnimationAsset.h"
#include "render/SkeletalMeshAsset.h"
#include "render/StaticMeshAsset.h"
#include "scene/Actor.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace editor {

MeshService::Context::Context(EditorContext& ctx)
    :       document(ctx.document) {}

void MeshService::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

namespace detail_mesh_service {

std::string lowerAscii(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string trimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string sanitizeMeshStem(const std::string& source) {
    std::string out = trimText(source);
    for (char& c : out) {
        const unsigned char ch = static_cast<unsigned char>(c);
        if (ch < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' ||
            c == '?' || c == '*') {
            c = '_';
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    if (out.empty()) out = "mesh";
    return out;
}

bool matchesDirectAsset(const std::string& relative_path, const std::string& dir_rel,
                        const std::string& extension) {
    namespace fs = std::filesystem;
    const fs::path relative = fs::u8path(relative_path).lexically_normal();
    if (relative.empty() || relative.has_root_path()) return false;
    if (lowerAscii(relative.extension().u8string()) != extension) return false;
    return relative.parent_path() == fs::u8path(dir_rel).lexically_normal();
}

}  // namespace detail_mesh_service
using namespace detail_mesh_service;

std::string MeshService::projectRoot() const {
    if (!ctx_) return std::string();
    if (ctx_->document.project_path_.empty()) return std::string();
    return std::filesystem::u8path(ctx_->document.project_path_).parent_path().u8string();
}

std::string MeshService::resourceDirName() const {
    if (!ctx_) return "data";
    const std::string& res = ctx_->document.project_.resourceDirectory();
    return res.empty() ? std::string("data") : res;
}

std::string MeshService::meshRelativeDir() const {
    return (std::filesystem::u8path(resourceDirName()) / "meshes").generic_u8string();
}

std::string MeshService::meshResourceDir() const {
    const std::string root = projectRoot();
    if (root.empty()) return std::string();
    return (std::filesystem::u8path(root) / std::filesystem::u8path(resourceDirName()) / "meshes").u8string();
}

std::string MeshService::skeletalMeshRelativeDir() const {
    return (std::filesystem::u8path(resourceDirName()) / "skeletal_meshes").generic_u8string();
}

std::string MeshService::skeletalMeshResourceDir() const {
    const std::string root = projectRoot();
    if (root.empty()) return std::string();
    return (std::filesystem::u8path(root) / std::filesystem::u8path(resourceDirName()) / "skeletal_meshes").u8string();
}

std::string MeshService::animationRelativeDir() const {
    return (std::filesystem::u8path(resourceDirName()) / "animations").generic_u8string();
}

std::string MeshService::animationResourceDir() const {
    const std::string root = projectRoot();
    if (root.empty()) return std::string();
    return (std::filesystem::u8path(root) / std::filesystem::u8path(resourceDirName()) / "animations").u8string();
}

std::filesystem::path MeshService::absolutePath(const std::string& relative_path) const {
    const std::string root = projectRoot();
    if (root.empty()) return std::filesystem::u8path(relative_path);
    return std::filesystem::u8path(root) / std::filesystem::u8path(relative_path);
}

bool MeshService::exists(const std::string& relative_path) const {
    if (relative_path.empty() || projectRoot().empty()) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(absolutePath(relative_path), ec);
}

bool MeshService::decodeImportMesh(const std::string& source_path, core::MeshAsset* out_data, std::string* error) const {
    if (!out_data) return false;
    core::MeshAsset data;
    if (!core::readStaticGlb(source_path, &data, error)) return false;
    if (!core::makeMeshAsset(data, error)) return false;
    *out_data = std::move(data);
    return true;
}

std::string MeshService::makeUniqueMeshPath(const std::string& source_path) const {
    namespace fs = std::filesystem;
    if (!ctx_ || projectRoot().empty()) return std::string();
    const fs::path source = fs::u8path(source_path);
    const std::string stem = sanitizeMeshStem(source.stem().u8string());
    const fs::path mesh_dir = fs::u8path(meshResourceDir());
    std::error_code ec;
    std::string file_name = stem + core::meshAssetExtension();
    for (int i = 2; i < 10000; ++i) {
        if (!fs::exists(mesh_dir / fs::u8path(file_name), ec)) break;
        file_name = stem + "_" + std::to_string(i) + core::meshAssetExtension();
    }
    return (fs::u8path(resourceDirName()) / fs::u8path("meshes") / fs::u8path(file_name)).generic_u8string();
}

std::string MeshService::makeUniquePath(const std::string& relative_dir, const std::string& resource_dir,
                                        const std::string& extension, const std::string& source_stem) const {
    namespace fs = std::filesystem;
    if (!ctx_ || projectRoot().empty()) return std::string();
    const std::string stem = sanitizeMeshStem(source_stem);
    const fs::path directory = fs::u8path(projectRoot()) / fs::u8path(resourceDirName()) / fs::u8path(resource_dir);
    std::error_code ec;
    std::string file_name = stem + extension;
    for (int i = 2; i < 10000; ++i) {
        if (!fs::exists(directory / fs::u8path(file_name), ec)) break;
        file_name = stem + "_" + std::to_string(i) + extension;
    }
    return (fs::u8path(relative_dir) / fs::u8path(file_name)).generic_u8string();
}

bool MeshService::commitAsset(const std::string& relative_path, const core::MeshAsset& data, std::string* error) {
    if (!ctx_ || relative_path.empty()) {
        if (error) *error = pick("网格体路径无效", "Invalid mesh path");
        return false;
    }
    const std::filesystem::path abs = absolutePath(relative_path);
    std::error_code ec;
    std::filesystem::create_directories(abs.parent_path(), ec);
    if (ec) {
        if (error) *error = pick("无法创建网格体目录", "Cannot create mesh directory");
        return false;
    }
    if (!core::saveStaticMeshAsset(abs.u8string(), data, error)) return false;
    ++revision_;
    LOG_FILE_INFO("mesh saved: {} ({} vertices, {} indices)", relative_path, data.mesh.vertices.size(),
                  data.mesh.indices.size());
    return true;
}

std::string MeshService::importMesh(const std::string& source_path, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return std::string();
    };
    if (!ctx_ || projectRoot().empty()) {
        return fail(pick("请先保存项目后再导入静态网格体", "Save the project before importing static meshes"));
    }
    core::MeshAsset data;
    if (!decodeImportMesh(source_path, &data, error)) return std::string();
    const std::string relative_path = makeUniqueMeshPath(source_path);
    if (relative_path.empty()) return fail(pick("无法生成网格体文件名", "Cannot generate mesh path"));
    if (!commitAsset(relative_path, data, error)) return std::string();
    LOG_FILE_INFO("mesh imported: {} -> {} ({} vertices, {} triangles)", source_path, relative_path,
                  data.mesh.vertices.size(), data.mesh.indices.size() / 3);
    return relative_path;
}

std::string MeshService::importModel(const std::string& source_path, ModelImportResult* out, std::string* error) {
    if (out) *out = ModelImportResult();
    if (error) error->clear();
    const std::string extension = lowerAscii(std::filesystem::u8path(source_path).extension().u8string());
    if (extension == ".fbx") return importFbxModel(source_path, out, error);
    if (extension != ".glb") {
        if (error) *error = pick("仅支持 .glb 或 .fbx 模型文件", "Only .glb or .fbx model files are supported");
        return std::string();
    }
    if (!ctx_ || projectRoot().empty()) {
        if (error) *error = pick("请先保存项目后再导入模型", "Save the project before importing models");
        return std::string();
    }
    core::MeshAsset data;
    if (!decodeImportMesh(source_path, &data, error)) return std::string();
    const std::string relative_path = makeUniqueMeshPath(source_path);
    if (relative_path.empty() || !commitAsset(relative_path, data, error)) {
        if (error && error->empty()) *error = pick("模型写入失败", "Failed to write model asset");
        return std::string();
    }
    if (out) out->static_meshes.push_back(relative_path);
    return relative_path;
}

std::string MeshService::createGeneratedMesh(const std::string& base_name, const core::MeshAsset& data,
                                             std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return std::string();
    };
    if (!ctx_ || projectRoot().empty()) {
        return fail(pick("请先保存项目后再创建网格体", "Save the project before creating meshes"));
    }
    const std::string relative_path =
        makeUniquePath(meshRelativeDir(), "meshes", core::meshAssetExtension(), base_name);
    if (relative_path.empty()) return fail(pick("无法生成网格体文件名", "Cannot generate mesh path"));
    if (!commitAsset(relative_path, data, error)) return std::string();
    LOG_FILE_INFO("mesh generated: {} ({} vertices, {} triangles)", relative_path, data.mesh.vertices.size(),
                  data.mesh.indices.size() / 3);
    return relative_path;
}

bool MeshService::saveEditedMesh(const std::string& relative_path, const core::MeshAsset& data,
                                 std::string* error) {
    if (error) error->clear();
    if (!ctx_ || projectRoot().empty()) {
        if (error) *error = pick("请先保存项目后再保存网格体设置", "Save the project before saving mesh settings");
        return false;
    }
    const std::filesystem::path relative = std::filesystem::u8path(relative_path).lexically_normal();
    const std::string key = relative.generic_u8string();
    if (!matchesDirectAsset(key, meshRelativeDir(), core::meshAssetExtension()) || !exists(key)) {
        if (error) *error = pick("网格体不存在或无法保存", "Mesh does not exist or cannot be saved");
        return false;
    }
    const auto prepared = core::makeMeshAsset(data, error);
    if (!prepared) return false;
    if (!commitAsset(key, *prepared, error)) return false;
    std::string reload_error;
    if (!ctx_->document.world_.reloadMeshAsset(key, &reload_error)) {
        if (error) {
            *error = reload_error.empty()
                         ? std::string(pick("网格体设置已写入，但重新加载失败", "Mesh settings written but reload failed"))
                         : reload_error;
        }
        return false;
    }
    LOG_FILE_INFO("mesh settings saved: {}", key);
    return true;
}

std::string MeshService::importFbxModel(const std::string& source_path, ModelImportResult* out, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (out) *out = ModelImportResult();
        if (error) *error = message;
        return std::string();
    };
    if (!ctx_ || projectRoot().empty()) {
        return fail(pick("请先保存项目后再导入模型", "Save the project before importing models"));
    }
    core::FbxImportResult extracted;
    if (!core::readFbx(source_path, &extracted, error)) {
        if (error && error->empty()) *error = pick("FBX 解析失败", "FBX parsing failed");
        return std::string();
    }
    namespace fs = std::filesystem;
    ModelImportResult summary;
    summary.warnings = extracted.warnings;
    const std::string source_stem = sanitizeMeshStem(fs::u8path(source_path).stem().u8string());
    for (size_t i = 0; i < extracted.static_meshes.size(); ++i) {
        core::FbxStaticMeshData& item = extracted.static_meshes[i];
        auto asset = core::makeMeshAsset(std::move(item.mesh), error);
        if (!asset) return fail(error && !error->empty() ? *error : std::string("Invalid static mesh"));
        std::string stem = source_stem;
        if (extracted.static_meshes.size() > 1 && !item.name.empty()) stem += "_" + sanitizeMeshStem(item.name);
        const std::string relative_path =
            makeUniquePath(meshRelativeDir(), "meshes", core::meshAssetExtension(), stem);
        if (relative_path.empty() || !commitAsset(relative_path, *asset, error)) {
            return fail(error && !error->empty() ? *error : std::string("Failed to write static mesh"));
        }
        summary.static_meshes.push_back(relative_path);
    }
    for (size_t i = 0; i < extracted.skeletal_meshes.size(); ++i) {
        core::FbxSkeletalMeshData& item = extracted.skeletal_meshes[i];
        auto asset = core::makeSkeletalMeshAsset(std::move(item.mesh), error);
        if (!asset) return fail(error && !error->empty() ? *error : std::string("Invalid skeletal mesh"));
        std::string stem = source_stem;
        if (extracted.skeletal_meshes.size() > 1 && !item.name.empty()) stem += "_" + sanitizeMeshStem(item.name);
        const std::string relative_path =
            makeUniquePath(skeletalMeshRelativeDir(), "skeletal_meshes", core::skeletalMeshAssetExtension(), stem);
        if (relative_path.empty()) return fail(pick("无法生成骨骼网格体文件名", "Cannot generate skeletal mesh path"));
        const fs::path absolute = absolutePath(relative_path);
        std::error_code ec;
        fs::create_directories(absolute.parent_path(), ec);
        if (ec || !core::saveSkeletalMeshAsset(absolute.u8string(), *asset, error)) {
            return fail(error && !error->empty() ? *error : std::string("Failed to write skeletal mesh"));
        }
        ++revision_;
        summary.skeletal_meshes.push_back(relative_path);
    }
    for (size_t i = 0; i < extracted.animations.size(); ++i) {
        core::FbxAnimationData& item = extracted.animations[i];
        std::shared_ptr<const core::SkeletalAnimationAsset> asset;
        if (!core::makeSkeletalAnimationAsset(std::move(item.animation), &asset, error)) {
            return fail(error && !error->empty() ? *error : std::string("Invalid skeletal animation"));
        }
        std::string stem = source_stem + "_anim";
        if (extracted.animations.size() > 1 && !item.name.empty())
            stem = source_stem + "_" + sanitizeMeshStem(item.name);
        const std::string relative_path = makeUniquePath(animationRelativeDir(), "animations",
                                                         core::skeletalAnimationAssetExtension(), stem);
        if (relative_path.empty()) return fail(pick("无法生成骨骼动作文件名", "Cannot generate animation path"));
        const fs::path absolute = absolutePath(relative_path);
        std::error_code ec;
        fs::create_directories(absolute.parent_path(), ec);
        if (ec || !core::saveSkeletalAnimationAsset(absolute.u8string(), *asset, error)) {
            return fail(error && !error->empty() ? *error : std::string("Failed to write skeletal animation"));
        }
        ++revision_;
        summary.animations.push_back(relative_path);
    }
    if (out) *out = std::move(summary);
    const ModelImportResult& done = out ? *out : summary;
    if (!done.static_meshes.empty()) return done.static_meshes.front();
    if (!done.skeletal_meshes.empty()) return done.skeletal_meshes.front();
    if (!done.animations.empty()) return done.animations.front();
    return fail(pick("FBX 中没有可导入的网格体", "FBX contains no importable meshes"));
}

std::vector<MeshAssetEntry> MeshService::listMeshes() const {
    namespace fs = std::filesystem;
    std::vector<MeshAssetEntry> entries;
    const std::string mesh_dir = meshResourceDir();
    if (mesh_dir.empty()) return entries;
    std::error_code ec;
    if (!fs::exists(fs::u8path(mesh_dir), ec) || !fs::is_directory(fs::u8path(mesh_dir), ec)) return entries;
    const std::string ext = core::meshAssetExtension();
    for (const auto& entry : fs::directory_iterator(fs::u8path(mesh_dir), ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        if (lowerAscii(entry.path().extension().u8string()) != ext) continue;
        core::StaticMeshAssetHeader header;
        std::string header_error;
        if (!core::readStaticMeshAssetHeader(entry.path().u8string(), &header, &header_error)) continue;
        MeshAssetEntry item;
        item.relative_path =
            (fs::u8path(meshRelativeDir()) / fs::u8path(entry.path().filename().u8string())).generic_u8string();
        item.display_name = entry.path().stem().u8string();
        item.vertex_count = header.vertex_count;
        item.index_count = header.index_count;
        item.triangle_count = header.index_count / 3;
        item.part_count = header.part_count;
        item.material_count = header.material_count;
        entries.push_back(std::move(item));
    }
    std::sort(entries.begin(), entries.end(),
              [](const MeshAssetEntry& a, const MeshAssetEntry& b) { return a.display_name < b.display_name; });
    return entries;
}

std::vector<SkeletalMeshAssetEntry> MeshService::listSkeletalMeshes() const {
    namespace fs = std::filesystem;
    std::vector<SkeletalMeshAssetEntry> entries;
    const std::string directory = skeletalMeshResourceDir();
    if (directory.empty()) return entries;
    std::error_code ec;
    if (!fs::exists(fs::u8path(directory), ec) || !fs::is_directory(fs::u8path(directory), ec)) return entries;
    const std::string extension = core::skeletalMeshAssetExtension();
    for (const auto& entry : fs::directory_iterator(fs::u8path(directory), ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        if (lowerAscii(entry.path().extension().u8string()) != extension) continue;
        core::SkeletalMeshAssetHeader header;
        std::string header_error;
        if (!core::readSkeletalMeshAssetHeader(entry.path().u8string(), &header, &header_error)) continue;
        SkeletalMeshAssetEntry item;
        item.relative_path =
            (fs::u8path(skeletalMeshRelativeDir()) / fs::u8path(entry.path().filename().u8string())).generic_u8string();
        item.display_name = entry.path().stem().u8string();
        item.vertex_count = header.vertex_count;
        item.triangle_count = header.index_count / 3;
        item.joint_count = header.joint_count;
        entries.push_back(std::move(item));
    }
    std::sort(entries.begin(), entries.end(),
              [](const SkeletalMeshAssetEntry& a, const SkeletalMeshAssetEntry& b) {
                  return a.display_name < b.display_name;
              });
    return entries;
}

std::vector<AnimationAssetEntry> MeshService::listAnimations() const {
    namespace fs = std::filesystem;
    std::vector<AnimationAssetEntry> entries;
    const std::string directory = animationResourceDir();
    if (directory.empty()) return entries;
    std::error_code ec;
    if (!fs::exists(fs::u8path(directory), ec) || !fs::is_directory(fs::u8path(directory), ec)) return entries;
    const std::string extension = core::skeletalAnimationAssetExtension();
    for (const auto& entry : fs::directory_iterator(fs::u8path(directory), ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        if (lowerAscii(entry.path().extension().u8string()) != extension) continue;
        core::SkeletalAnimationAssetHeader header;
        std::string header_error;
        if (!core::readSkeletalAnimationAssetHeader(entry.path().u8string(), &header, &header_error)) continue;
        AnimationAssetEntry item;
        item.relative_path =
            (fs::u8path(animationRelativeDir()) / fs::u8path(entry.path().filename().u8string())).generic_u8string();
        item.display_name = entry.path().stem().u8string();
        item.clip_count = header.clip_count;
        item.joint_count = header.joint_count;
        item.total_duration = header.total_duration;
        entries.push_back(std::move(item));
    }
    std::sort(entries.begin(), entries.end(),
              [](const AnimationAssetEntry& a, const AnimationAssetEntry& b) {
                  return a.display_name < b.display_name;
              });
    return entries;
}

bool MeshService::loadAsset(const std::string& relative_path, core::MeshAsset* out, std::string* error) const {
    return core::loadStaticMeshAsset(absolutePath(relative_path).u8string(), out, error);
}

bool MeshService::loadSkeletalAsset(const std::string& relative_path, core::SkeletalMeshData* out,
                                    std::string* error) const {
    return core::loadSkeletalMeshAsset(absolutePath(relative_path).u8string(), out, error);
}

bool MeshService::loadAnimationAsset(const std::string& relative_path, core::SkeletalAnimationAsset* out,
                                     std::string* error) const {
    return core::loadSkeletalAnimationAsset(absolutePath(relative_path).u8string(), out, error);
}

int MeshService::staticMeshReferenceCount(const std::string& relative_path) const {
    if (!ctx_ || relative_path.empty()) return 0;
    int count = 0;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            const auto* mesh = dynamic_cast<const core::StaticMeshComponent*>(component.get());
            if (mesh && dynamic_cast<const core::SkeletalMeshComponent*>(component.get()) == nullptr &&
                mesh->meshAssetId() == relative_path) {
                ++count;
            }
        }
    }
    for (const core::VegetationType& type : ctx_->document.world_.vegetation().types()) {
        for (const core::VegetationMeshEntry& mesh : type.meshes) {
            if (!mesh.skeletal && mesh.mesh_asset_id == relative_path) ++count;
        }
    }
    return count;
}

int MeshService::skeletalMeshReferenceCount(const std::string& relative_path) const {
    if (!ctx_ || relative_path.empty()) return 0;
    int count = 0;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            const auto* skeletal = dynamic_cast<const core::SkeletalMeshComponent*>(component.get());
            if (skeletal && skeletal->meshAssetId() == relative_path) ++count;
        }
    }
    for (const core::VegetationType& type : ctx_->document.world_.vegetation().types()) {
        for (const core::VegetationMeshEntry& mesh : type.meshes) {
            if (mesh.skeletal && mesh.mesh_asset_id == relative_path) ++count;
        }
    }
    return count;
}

int MeshService::animationReferenceCount(const std::string& relative_path) const {
    if (!ctx_ || relative_path.empty()) return 0;
    int count = 0;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            const auto* skeletal = dynamic_cast<const core::SkeletalMeshComponent*>(component.get());
            if (skeletal && skeletal->animationAssetId() == relative_path) ++count;
        }
    }
    for (const core::VegetationType& type : ctx_->document.world_.vegetation().types()) {
        if (type.animation_enabled && type.animation_asset_id == relative_path) ++count;
    }
    return count;
}

bool MeshService::deleteMeshAsset(const std::string& relative_path, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    if (error) error->clear();
    if (!ctx_ || projectRoot().empty()) {
        return fail(pick("请先保存项目后再删除网格体", "Save the project before deleting meshes"));
    }
    const std::filesystem::path relative = std::filesystem::u8path(relative_path).lexically_normal();
    const std::string relative_key = relative.generic_u8string();
    if (!matchesDirectAsset(relative_key, meshRelativeDir(), core::meshAssetExtension())) {
        return fail(pick("网格体路径无效", "Invalid mesh path"));
    }
    std::error_code ec;
    const std::filesystem::path absolute = absolutePath(relative_key);
    if (!std::filesystem::is_regular_file(absolute, ec)) {
        return fail(pick("网格体文件不存在", "Mesh file not found"));
    }
    if (!std::filesystem::remove(absolute, ec) || ec) {
        return fail(std::string(pick("删除网格体失败：", "Failed to delete mesh: ")) +
                    (ec ? ec.message() : std::string(pick("文件删除失败", "File removal failed"))));
    }
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component.get());
            if (!mesh || dynamic_cast<core::SkeletalMeshComponent*>(component.get()) != nullptr) continue;
            if (mesh->meshAssetId() == relative_key) mesh->setMesh(mesh->mesh());
        }
    }
    for (core::VegetationType& type : ctx_->document.world_.vegetation().types()) {
        type.meshes.erase(
            std::remove_if(type.meshes.begin(), type.meshes.end(),
                           [&](const core::VegetationMeshEntry& mesh) {
                               return !mesh.skeletal && mesh.mesh_asset_id == relative_key;
                           }),
            type.meshes.end());
    }
    ctx_->document.world_.vegetation().markDirty();
    ++revision_;
    LOG_FILE_INFO("mesh deleted: {}", relative_key);
    return true;
}

bool MeshService::deleteSkeletalMeshAsset(const std::string& relative_path, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    if (error) error->clear();
    if (!ctx_ || projectRoot().empty()) {
        return fail(pick("请先保存项目后再删除骨骼网格体", "Save the project before deleting skeletal meshes"));
    }
    const std::filesystem::path relative = std::filesystem::u8path(relative_path).lexically_normal();
    const std::string relative_key = relative.generic_u8string();
    if (!matchesDirectAsset(relative_key, skeletalMeshRelativeDir(), core::skeletalMeshAssetExtension())) {
        return fail(pick("骨骼网格体路径无效", "Invalid skeletal mesh path"));
    }
    std::error_code ec;
    const std::filesystem::path absolute = absolutePath(relative_key);
    if (!std::filesystem::is_regular_file(absolute, ec)) {
        return fail(pick("骨骼网格体文件不存在", "Skeletal mesh file not found"));
    }
    if (!std::filesystem::remove(absolute, ec) || ec) {
        return fail(std::string(pick("删除骨骼网格体失败：", "Failed to delete skeletal mesh: ")) +
                    (ec ? ec.message() : std::string(pick("文件删除失败", "File removal failed"))));
    }
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            auto* skeletal = dynamic_cast<core::SkeletalMeshComponent*>(component.get());
            if (skeletal && skeletal->meshAssetId() == relative_key) skeletal->setSkeletalResource(nullptr, "");
        }
    }
    for (core::VegetationType& type : ctx_->document.world_.vegetation().types()) {
        type.meshes.erase(
            std::remove_if(type.meshes.begin(), type.meshes.end(),
                           [&](const core::VegetationMeshEntry& mesh) {
                               return mesh.skeletal && mesh.mesh_asset_id == relative_key;
                           }),
            type.meshes.end());
    }
    ctx_->document.world_.vegetation().markDirty();
    ++revision_;
    LOG_FILE_INFO("skeletal mesh deleted: {}", relative_key);
    return true;
}

bool MeshService::deleteAnimationAsset(const std::string& relative_path, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    if (error) error->clear();
    if (!ctx_ || projectRoot().empty()) {
        return fail(pick("请先保存项目后再删除骨骼动作", "Save the project before deleting animations"));
    }
    const std::filesystem::path relative = std::filesystem::u8path(relative_path).lexically_normal();
    const std::string relative_key = relative.generic_u8string();
    if (!matchesDirectAsset(relative_key, animationRelativeDir(), core::skeletalAnimationAssetExtension())) {
        return fail(pick("骨骼动作路径无效", "Invalid animation path"));
    }
    std::error_code ec;
    const std::filesystem::path absolute = absolutePath(relative_key);
    if (!std::filesystem::is_regular_file(absolute, ec)) {
        return fail(pick("骨骼动作文件不存在", "Animation file not found"));
    }
    if (!std::filesystem::remove(absolute, ec) || ec) {
        return fail(std::string(pick("删除骨骼动作失败：", "Failed to delete animation: ")) +
                    (ec ? ec.message() : std::string(pick("文件删除失败", "File removal failed"))));
    }
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            auto* skeletal = dynamic_cast<core::SkeletalMeshComponent*>(component.get());
            if (skeletal && skeletal->animationAssetId() == relative_key) skeletal->clearAnimationResource();
        }
    }
    for (core::VegetationType& type : ctx_->document.world_.vegetation().types()) {
        if (type.animation_asset_id == relative_key) {
            type.animation_asset_id.clear();
            type.animation_enabled = false;
        }
    }
    ctx_->document.world_.vegetation().markDirty();
    ++revision_;
    LOG_FILE_INFO("animation deleted: {}", relative_key);
    return true;
}

}  // namespace editor
}  // namespace cec

#include "editor/TextureService.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "diagnostics/Log.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorStatus.h"
#include "editor/MaterialService.h"
#include "i18n/I18n.h"
#include "render/TextureAsset.h"
#include "scene/Actor.h"
#include "scene/MaterialSlot.h"
#include "scene/StaticMeshComponent.h"

namespace cec {
namespace editor {

TextureService::Context::Context(EditorContext& ctx)
    :       document(ctx.document),
      materials(ctx.materials),
      workbenches(ctx.workbenches) {}

void TextureService::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

namespace detail_texture_service {

std::string trimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string lowerAscii(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

bool validTextureStem(const std::string& stem) {
    if (stem.empty() || stem == "." || stem == "..") return false;
    if (stem.front() == '.' || stem.back() == ' ' || stem.back() == '.') return false;
    for (char c : stem) {
        const unsigned char ch = static_cast<unsigned char>(c);
        if (ch < 0x20) return false;
        if (c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' || c == '?' || c == '*') {
            return false;
        }
    }
    return true;
}

std::string sanitizeTextureStem(const std::string& source) {
    std::string out = trimText(source);
    for (char& c : out) {
        const unsigned char ch = static_cast<unsigned char>(c);
        if (ch < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' ||
            c == '?' || c == '*') {
            c = '_';
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    if (out.empty()) out = "texture";
    return out;
}

bool replaceAllText(std::string& text, const std::string& from, const std::string& to) {
    if (from.empty() || from == to) return false;
    bool changed = false;
    size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
        changed = true;
    }
    return changed;
}

void replaceReference(std::string& value, const std::string& old_path, const std::string& new_path) {
    std::string replaced;
    if (core::replaceTextureReference(value, old_path, new_path, &replaced)) value = replaced;
}

void replaceSlotTextures(core::MaterialSlot& slot, const std::string& old_path, const std::string& new_path) {
    for (core::MaterialTextureOverride& item : slot.textures) replaceReference(item.path, old_path, new_path);
}

std::string textureDisplayName(const std::string& relative_path) {
    std::filesystem::path path = std::filesystem::u8path(relative_path);
    return path.stem().u8string();
}

}  // namespace detail_texture_service
using namespace detail_texture_service;

std::string TextureService::projectRoot() const {
    if (!ctx_) return std::string();
    if (ctx_->document.project_path_.empty()) return std::string();
    return std::filesystem::u8path(ctx_->document.project_path_).parent_path().u8string();
}

std::string TextureService::resourceDirName() const {
    if (!ctx_) return "data";
    const std::string& res = ctx_->document.project_.resourceDirectory();
    return res.empty() ? std::string("data") : res;
}

std::string TextureService::textureRelativeDir() const {
    return (std::filesystem::u8path(resourceDirName()) / "textures").generic_u8string();
}

std::string TextureService::textureResourceDir() const {
    const std::string root = projectRoot();
    if (root.empty()) return std::string();
    return (std::filesystem::u8path(root) / std::filesystem::u8path(resourceDirName()) / "textures").u8string();
}

std::filesystem::path TextureService::absolutePath(const std::string& relative_path) const {
    const std::string root = projectRoot();
    if (root.empty()) return std::filesystem::u8path(relative_path);
    return std::filesystem::u8path(root) / std::filesystem::u8path(relative_path);
}

bool TextureService::exists(const std::string& relative_path) const {
    if (relative_path.empty() || projectRoot().empty()) return false;
    std::error_code ec;
    const std::filesystem::path abs = absolutePath(relative_path);
    return std::filesystem::is_regular_file(abs, ec);
}

bool TextureService::decodeImportImage(const std::string& source_path, TextureImportMode mode,
                                       core::TextureAssetData* out_data, std::string* error) const {
    if (!out_data) return false;
    core::TextureAssetData data;
    std::string decode_error;
    if (!core::decodeImageFile(source_path, &data.pixels, &data.width, &data.height, &decode_error)) {
        if (error) *error = std::string(pick("图片读取失败：", "Failed to decode image: ")) + decode_error;
        return false;
    }
    if (mode == TextureImportMode::CompressSquare && data.width != data.height) {
        if (!core::makeTextureSquare(&data, false)) {
            if (error) *error = pick("压缩为正方形失败", "Failed to compress image to square");
            return false;
        }
    }
    *out_data = std::move(data);
    return true;
}

std::string TextureService::makeUniqueTexturePath(const std::string& source_path) const {
    namespace fs = std::filesystem;
    if (!ctx_ || projectRoot().empty()) return std::string();
    const fs::path source = fs::u8path(source_path);
    const std::string stem = sanitizeTextureStem(source.stem().u8string());
    const fs::path texture_dir = fs::u8path(textureResourceDir());
    std::error_code ec;
    std::string file_name = stem + core::textureAssetExtension();
    for (int i = 2; i < 10000; ++i) {
        if (!fs::exists(texture_dir / fs::u8path(file_name), ec)) break;
        file_name = stem + "_" + std::to_string(i) + core::textureAssetExtension();
    }
    return (fs::u8path(resourceDirName()) / fs::u8path("textures") / fs::u8path(file_name)).generic_u8string();
}

bool TextureService::commitAsset(const std::string& relative_path, const core::TextureAssetData& data,
                                 std::string* error) {
    if (!ctx_ || relative_path.empty()) {
        if (error) *error = pick("纹理路径无效", "Invalid texture path");
        return false;
    }
    if (!saveAsset(relative_path, data, error)) return false;
    ++revision_;
    if (ctx_) ctx_->materials.materials_.touch();
    LOG_FILE_INFO("texture saved: {} ({}x{})", relative_path, data.width, data.height);
    return true;
}

void TextureService::discardTextureFile(const std::string& relative_path) {
    if (!ctx_ || relative_path.empty() || projectRoot().empty()) return;
    std::error_code ec;
    const std::filesystem::path abs = absolutePath(relative_path);
    std::filesystem::remove(abs, ec);
    ++revision_;
    if (ctx_) ctx_->materials.materials_.touch();
    LOG_FILE_INFO("texture discarded: {}", relative_path);
}

std::string TextureService::importTexture(const std::string& source_path, TextureImportMode mode, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return std::string();
    };
    if (!ctx_ || projectRoot().empty()) {
        return fail(pick("请先保存项目后再导入纹理", "Save the project before importing textures"));
    }
    core::TextureAssetData data;
    if (!decodeImportImage(source_path, mode, &data, error)) return std::string();
    const std::string relative_path = makeUniqueTexturePath(source_path);
    if (relative_path.empty()) return fail(pick("无法生成纹理文件名", "Cannot generate texture path"));
    if (!commitAsset(relative_path, data, error)) return std::string();
    LOG_FILE_INFO("texture imported: {} ({}x{}) -> {}", source_path, data.width, data.height, relative_path);
    return relative_path;
}

std::vector<TextureAssetEntry> TextureService::listTextures() const {
    namespace fs = std::filesystem;
    std::vector<TextureAssetEntry> entries;
    const std::string texture_dir = textureResourceDir();
    if (texture_dir.empty()) return entries;
    std::error_code ec;
    if (!fs::exists(fs::u8path(texture_dir), ec) || !fs::is_directory(fs::u8path(texture_dir), ec)) return entries;
    const std::string ext = core::textureAssetExtension();
    for (const auto& entry : fs::directory_iterator(fs::u8path(texture_dir), ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        if (lowerAscii(entry.path().extension().u8string()) != ext) continue;
        core::TextureAssetHeader header;
        std::string header_error;
        if (!core::readTextureAssetHeader(entry.path().u8string(), &header, &header_error)) continue;
        TextureAssetEntry item;
        item.relative_path =
            (fs::u8path(textureRelativeDir()) / fs::u8path(entry.path().filename().u8string())).generic_u8string();
        item.display_name = entry.path().stem().u8string();
        item.width = header.width;
        item.height = header.height;
        item.has_normal = header.has_normal;
        item.has_roughness = header.has_roughness;
        entries.push_back(std::move(item));
    }
    std::sort(entries.begin(), entries.end(),
              [](const TextureAssetEntry& a, const TextureAssetEntry& b) { return a.display_name < b.display_name; });
    return entries;
}

bool TextureService::loadAsset(const std::string& relative_path, core::TextureAssetData* out, std::string* error) const {
    return core::loadTextureAsset(absolutePath(relative_path).u8string(), out, error);
}

bool TextureService::saveAsset(const std::string& relative_path, const core::TextureAssetData& data,
                               std::string* error) const {
    return core::saveTextureAsset(absolutePath(relative_path).u8string(), data, error);
}

int TextureService::referenceCountInMaterials(const std::string& relative_path) const {
    if (!ctx_ || relative_path.empty()) return 0;
    auto materialUsesTexture = [&](const core::MaterialAsset* material) {
        if (!material) return false;
        for (const core::MaterialTextureInfo& info : core::enumerateMaterialTextures(*material)) {
            std::string unused;
            if (core::replaceTextureReference(info.path, relative_path, "", &unused)) return true;
        }
        for (const core::MaterialTextureOverride& item : material->instance_texture_overrides) {
            std::string unused;
            if (core::replaceTextureReference(item.path, relative_path, "", &unused)) return true;
        }
        return false;
    };
    int count = 0;
    for (const core::MaterialAsset* material : ctx_->materials.materials_.projectMaterials()) {
        if (materialUsesTexture(material)) ++count;
    }
    for (const core::MaterialAsset* material : ctx_->materials.materials_.instanceMaterials()) {
        if (materialUsesTexture(material)) ++count;
    }
    return count;
}

bool TextureService::deleteAsset(const std::string& relative_path, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    if (!ctx_ || projectRoot().empty()) {
        return fail(pick("请先保存项目后再删除纹理", "Save the project before deleting textures"));
    }
    const std::filesystem::path relative = std::filesystem::u8path(relative_path).lexically_normal();
    if (relative.empty() || relative.has_root_path() ||
        lowerAscii(relative.extension().u8string()) != core::textureAssetExtension() ||
        relative.parent_path() != std::filesystem::u8path(textureRelativeDir()).lexically_normal()) {
        return fail(pick("纹理路径无效", "Invalid texture path"));
    }
    const std::filesystem::path absolute = absolutePath(relative.generic_u8string());
    std::error_code ec;
    if (!std::filesystem::is_regular_file(absolute, ec)) {
        return fail(pick("纹理文件不存在", "Texture file not found"));
    }
    if (!std::filesystem::remove(absolute, ec) || ec) {
        return fail(std::string(pick("删除纹理失败：", "Failed to delete texture: ")) +
                    (ec ? ec.message() : std::string(pick("文件删除失败", "File removal failed"))));
    }
    const std::string relative_key = relative.generic_u8string();
    const int cleared = ctx_->materials.materials_.clearTextureReferences(relative_key,
                                                                           ctx_->materials.materialResourceDir());
    ctx_->materials.materials_.touch();
    ctx_->workbenches.resetTextureEditorForDeletedTexture(relative_key);
    core::invalidateTextureAssets();
    ++revision_;
    LOG_FILE_INFO("texture deleted: {} ({} material references cleared)", relative_key, cleared);
    return true;
}

bool TextureService::generateNormalMap(const std::string& relative_path, float strength, std::string* error) {
    core::TextureAssetData data;
    if (!loadAsset(relative_path, &data, error)) return false;
    core::generateNormalMapPixels(data.pixels.data(), data.width, data.height, strength, &data.normal_pixels);
    if (data.normal_pixels.empty()) {
        if (error) *error = pick("法线贴图生成失败", "Normal map generation failed");
        return false;
    }
    if (!saveAsset(relative_path, data, error)) return false;
    ++revision_;
    if (ctx_) ctx_->materials.materials_.touch();
    return true;
}

bool TextureService::generateRoughnessMap(const std::string& relative_path, std::string* error) {
    core::TextureAssetData data;
    if (!loadAsset(relative_path, &data, error)) return false;
    core::generateRoughnessMapPixels(data.pixels.data(), data.width, data.height, &data.roughness_pixels);
    if (data.roughness_pixels.empty()) {
        if (error) *error = pick("粗糙度贴图生成失败", "Roughness map generation failed");
        return false;
    }
    if (!saveAsset(relative_path, data, error)) return false;
    ++revision_;
    if (ctx_) ctx_->materials.materials_.touch();
    return true;
}

bool TextureService::resizeTexture(const std::string& relative_path, int width, int height, std::string* error) {
    core::TextureAssetData data;
    if (!loadAsset(relative_path, &data, error)) return false;
    if (!core::resizeTextureAsset(&data, width, height)) {
        if (error) *error = pick("纹理尺寸无效或调整失败", "Invalid texture size or resize failed");
        return false;
    }
    if (!saveAsset(relative_path, data, error)) return false;
    ++revision_;
    if (ctx_) ctx_->materials.materials_.touch();
    return true;
}

bool TextureService::makeTextureSquare(const std::string& relative_path, bool crop, std::string* error) {
    core::TextureAssetData data;
    if (!loadAsset(relative_path, &data, error)) return false;
    if (!core::makeTextureSquare(&data, crop)) {
        if (error) *error = pick("纹理正方形处理失败", "Texture square processing failed");
        return false;
    }
    if (!saveAsset(relative_path, data, error)) return false;
    ++revision_;
    if (ctx_) ctx_->materials.materials_.touch();
    return true;
}

bool TextureService::cropTexture(const std::string& relative_path, float u0, float v0, float u1, float v1,
                                 std::string* error) {
    core::TextureAssetData data;
    if (!loadAsset(relative_path, &data, error)) return false;
    if (!core::cropTextureAsset(&data, u0, v0, u1, v1)) {
        if (error) *error = pick("裁剪选区无效或截取失败", "Invalid crop region or crop failed");
        return false;
    }
    if (!saveAsset(relative_path, data, error)) return false;
    ++revision_;
    if (ctx_) ctx_->materials.materials_.touch();
    return true;
}

bool TextureService::reimportTexture(const std::string& relative_path, const std::string& source_path,
                                     TextureImportMode mode, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    if (!ctx_ || relative_path.empty()) return fail(pick("纹理路径无效", "Invalid texture path"));
    core::TextureAssetData data;
    if (!decodeImportImage(source_path, mode, &data, error)) return false;
    if (!commitAsset(relative_path, data, error)) return false;
    LOG_FILE_INFO("texture reimported: {} -> {} ({}x{})", source_path, relative_path, data.width, data.height);
    return true;
}

void TextureService::replaceWorldReferences(const std::string& old_path, const std::string& new_path) {
    if (!ctx_) return;
    core::World& world = ctx_->document.world_;
    for (core::MaterialSlot& slot : world.terrainMaterials().slots()) replaceSlotTextures(slot, old_path, new_path);
    replaceReference(world.sky().environment_map, old_path, new_path);
    for (const std::shared_ptr<core::Actor>& actor : world.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            if (!component) continue;
            core::StaticMeshComponent* mesh = dynamic_cast<core::StaticMeshComponent*>(component.get());
            if (!mesh) continue;
            replaceReference(mesh->surface.color_map, old_path, new_path);
            replaceReference(mesh->surface.normal_map, old_path, new_path);
            replaceReference(mesh->surface.orm_map, old_path, new_path);
            for (int i = 0; i < mesh->materialSlotCount(); ++i) {
                core::MaterialSlot* slot = mesh->materialSlot(i);
                if (slot) replaceSlotTextures(*slot, old_path, new_path);
            }
        }
    }
}

void TextureService::rewriteProjectTextFiles(const std::string& old_path, const std::string& new_path) const {
    namespace fs = std::filesystem;
    const std::string root = projectRoot();
    if (root.empty()) return;
    static const std::set<std::string> kExtensions = {".mat",  ".pdscript", ".stgmap", ".stgproj",
                                                      ".cpp",  ".h",        ".hpp",    ".txt",
                                                      ".json", ".ini"};
    static const std::set<std::string> kSkipDirs = {"build", ".git", "intermediate", "out",
                                                    "obj",   "bin", ".vs",         "binaries"};
    std::error_code ec;
    fs::recursive_directory_iterator it(fs::u8path(root), fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec)) {
            const std::string dir_name = lowerAscii(it->path().filename().u8string());
            if (kSkipDirs.count(dir_name)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        if (!kExtensions.count(lowerAscii(it->path().extension().u8string()))) continue;
        const std::uintmax_t size = it->file_size(ec);
        if (ec || size > 8ull * 1024ull * 1024ull) continue;
        std::ifstream in(it->path(), std::ios::binary);
        if (!in.is_open()) continue;
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        if (content.find(old_path) == std::string::npos) continue;
        if (!replaceAllText(content, old_path, new_path)) continue;
        std::ofstream out(it->path(), std::ios::binary | std::ios::trunc);
        if (!out.is_open()) continue;
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
    }
}

bool TextureService::renameTexture(const std::string& relative_path, const std::string& new_name, std::string* error) {
    namespace fs = std::filesystem;
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    if (!ctx_ || projectRoot().empty()) {
        return fail(pick("请先保存项目后再重命名纹理", "Save the project before renaming textures"));
    }
    const fs::path old_rel = fs::u8path(relative_path).lexically_normal();
    if (old_rel.empty() || old_rel.has_root_path()) return fail(pick("纹理路径无效", "Invalid texture path"));
    std::string stem = trimText(new_name);
    const std::string ext = core::textureAssetExtension();
    if (stem.size() > ext.size() && lowerAscii(stem.substr(stem.size() - ext.size())) == ext) {
        stem = trimText(stem.substr(0, stem.size() - ext.size()));
    }
    if (!validTextureStem(stem)) {
        return fail(pick("纹理名称无效：不能为空且不能包含路径或特殊字符",
                         "Invalid texture name: cannot be empty or contain path/special characters"));
    }
    const fs::path dir_rel = old_rel.parent_path();
    const std::string new_rel_str = (dir_rel / fs::u8path(stem + ext)).generic_u8string();
    const std::string old_rel_str = old_rel.generic_u8string();
    if (new_rel_str == old_rel_str) return true;
    const fs::path old_abs = absolutePath(old_rel_str);
    const fs::path new_abs = absolutePath(new_rel_str);
    std::error_code ec;
    if (!fs::exists(old_abs, ec)) return fail(pick("纹理文件不存在", "Texture file not found"));
    if (fs::exists(new_abs, ec)) return fail(pick("同名纹理已存在", "A texture with that name already exists"));
    fs::rename(old_abs, new_abs, ec);
    if (ec) return fail(std::string(pick("重命名失败：", "Rename failed: ")) + ec.message());

    ctx_->materials.materials_.replaceTextureReferences(old_rel_str, new_rel_str,
                                                        ctx_->materials.materialResourceDir());
    ctx_->materials.materials_.touch();
    replaceWorldReferences(old_rel_str, new_rel_str);
    for (core::ProjectMap& map : ctx_->document.project_.maps()) {
        replaceAllText(map.scene_text, old_rel_str, new_rel_str);
    }
    rewriteProjectTextFiles(old_rel_str, new_rel_str);
    ctx_->workbenches.notifyTexturePathRenamed(old_rel_str, new_rel_str);
    core::invalidateTextureAssets();
    ++revision_;
    LOG_FILE_INFO("texture renamed: {} -> {}", old_rel_str, new_rel_str);
    return true;
}

}  // namespace editor
}  // namespace cec

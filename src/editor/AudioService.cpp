#include "editor/AudioService.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "diagnostics/Log.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "i18n/I18n.h"
#include "scene/Actor.h"
#include "scene/SoundSourceComponent.h"

namespace cec {
namespace editor {

AudioService::Context::Context(EditorContext& ctx)
    :       document(ctx.document) {}

void AudioService::bindContext(EditorContext& ctx) { ctx_.emplace(ctx); }

namespace detail_audio_service {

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

std::string sanitizeAudioStem(const std::string& source) {
    std::string out = trimText(source);
    for (char& c : out) {
        const unsigned char ch = static_cast<unsigned char>(c);
        if (ch < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' ||
            c == '?' || c == '*') {
            c = '_';
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    if (out.empty()) out = "audio";
    return out;
}

}  // namespace detail_audio_service
using namespace detail_audio_service;

std::string AudioService::projectRoot() const {
    if (!ctx_) return std::string();
    if (ctx_->document.project_path_.empty()) return std::string();
    return std::filesystem::u8path(ctx_->document.project_path_).parent_path().u8string();
}

std::string AudioService::resourceDirName() const {
    if (!ctx_) return "data";
    const std::string& res = ctx_->document.project_.resourceDirectory();
    return res.empty() ? std::string("data") : res;
}

std::string AudioService::audioRelativeDir() const {
    return (std::filesystem::u8path(resourceDirName()) / "audio").generic_u8string();
}

std::string AudioService::audioResourceDir() const {
    const std::string root = projectRoot();
    if (root.empty()) return std::string();
    return (std::filesystem::u8path(root) / std::filesystem::u8path(resourceDirName()) / "audio").u8string();
}

std::filesystem::path AudioService::absolutePath(const std::string& relative_path) const {
    const std::string root = projectRoot();
    if (root.empty()) return std::filesystem::u8path(relative_path);
    return std::filesystem::u8path(root) / std::filesystem::u8path(relative_path);
}

bool AudioService::exists(const std::string& relative_path) const {
    if (relative_path.empty() || projectRoot().empty()) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(absolutePath(relative_path), ec);
}

bool AudioService::decodeImportAudio(const std::string& source_path, core::AudioAssetData* out_data,
                                     std::string* error) const {
    if (!out_data) return false;
    core::AudioAssetData data;
    std::string decode_error;
    if (!core::decodeAudioFile(source_path, &data, &decode_error)) {
        if (error) *error = std::string(pick("音频读取失败：", "Failed to decode audio: ")) + decode_error;
        return false;
    }
    *out_data = std::move(data);
    return true;
}

std::string AudioService::makeUniqueAudioPath(const std::string& source_path) const {
    namespace fs = std::filesystem;
    if (!ctx_ || projectRoot().empty()) return std::string();
    const fs::path source = fs::u8path(source_path);
    const std::string stem = sanitizeAudioStem(source.stem().u8string());
    const fs::path audio_dir = fs::u8path(audioResourceDir());
    std::error_code ec;
    std::string file_name = stem + core::audioAssetExtension();
    for (int i = 2; i < 10000; ++i) {
        if (!fs::exists(audio_dir / fs::u8path(file_name), ec)) break;
        file_name = stem + "_" + std::to_string(i) + core::audioAssetExtension();
    }
    return (fs::u8path(resourceDirName()) / fs::u8path("audio") / fs::u8path(file_name)).generic_u8string();
}

bool AudioService::commitAsset(const std::string& relative_path, const core::AudioAssetData& data,
                               std::string* error) {
    if (!ctx_ || relative_path.empty()) {
        if (error) *error = pick("音频路径无效", "Invalid audio path");
        return false;
    }
    const std::filesystem::path abs = absolutePath(relative_path);
    std::error_code ec;
    std::filesystem::create_directories(abs.parent_path(), ec);
    if (ec) {
        if (error) *error = pick("无法创建音频目录", "Cannot create audio directory");
        return false;
    }
    if (!core::saveAudioAsset(abs.u8string(), data, error)) return false;
    ++revision_;
    LOG_FILE_INFO("audio saved: {} ({}ch, {}Hz, {}s)", relative_path, data.channels, data.sample_rate,
                  data.durationSeconds());
    return true;
}

bool AudioService::commitEditedAsset(const std::string& relative_path, const core::AudioAssetData& source,
                                     const core::AudioEditInfo& edit, std::string* error) {
    if (!ctx_ || relative_path.empty()) {
        if (error) *error = pick("音频路径无效", "Invalid audio path");
        return false;
    }
    const std::filesystem::path abs = absolutePath(relative_path);
    std::error_code ec;
    std::filesystem::create_directories(abs.parent_path(), ec);
    if (ec) {
        if (error) *error = pick("无法创建音频目录", "Cannot create audio directory");
        return false;
    }
    if (!core::saveAudioAssetWithEdit(abs.u8string(), source, edit, error)) return false;
    ++revision_;
    core::AudioAssetData effective;
    if (core::applyAudioEdit(source, edit, &effective, nullptr)) {
        LOG_FILE_INFO("audio saved: {} ({}ch, {}Hz, {}s)", relative_path, effective.channels,
                      effective.sample_rate, effective.durationSeconds());
    } else {
        LOG_FILE_INFO("audio saved: {}", relative_path);
    }
    return true;
}

std::string AudioService::importAudio(const std::string& source_path, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return std::string();
    };
    if (!ctx_ || projectRoot().empty()) {
        return fail(pick("请先保存项目后再导入音频", "Save the project before importing audio"));
    }
    core::AudioAssetData data;
    if (!decodeImportAudio(source_path, &data, error)) return std::string();
    const std::string relative_path = makeUniqueAudioPath(source_path);
    if (relative_path.empty()) return fail(pick("无法生成音频文件名", "Cannot generate audio path"));
    if (!commitAsset(relative_path, data, error)) return std::string();
    LOG_FILE_INFO("audio imported: {} -> {} ({}ch, {}Hz, {}s)", source_path, relative_path, data.channels,
                  data.sample_rate, data.durationSeconds());
    return relative_path;
}

bool AudioService::deleteAsset(const std::string& relative_path, std::string* error) {
    if (error) error->clear();
    if (!ctx_ || relative_path.empty() || core::isBuiltinAudioReference(relative_path)) {
        if (error) *error = pick("音频路径无效", "Invalid audio path");
        return false;
    }
    const std::filesystem::path absolute = absolutePath(relative_path);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(absolute, ec)) {
        if (error) *error = pick("音频文件不存在", "Audio file not found");
        return false;
    }
    if (!std::filesystem::remove(absolute, ec) || ec) {
        if (error) *error = ec ? ec.message() : pick("删除音频失败", "Failed to delete audio");
        return false;
    }
    preview_player_.close();
    ++revision_;
    LOG_FILE_INFO("audio deleted: {}", relative_path);
    return true;
}

int AudioService::referenceCountInCurrentMap(const std::string& relative_path) const {
    if (!ctx_ || relative_path.empty() || core::isBuiltinAudioReference(relative_path)) return 0;
    int count = 0;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            const auto* sound = dynamic_cast<const core::SoundSourceComponent*>(component.get());
            if (sound && sound->audioAsset() == relative_path) ++count;
        }
    }
    return count;
}

void AudioService::clearReferencesInCurrentMap(const std::string& relative_path) {
    if (!ctx_ || relative_path.empty() || core::isBuiltinAudioReference(relative_path)) return;
    for (const std::shared_ptr<core::Actor>& actor : ctx_->document.world_.actors()) {
        if (!actor) continue;
        for (const std::shared_ptr<core::Component>& component : actor->components()) {
            auto* sound = dynamic_cast<core::SoundSourceComponent*>(component.get());
            if (sound && sound->audioAsset() == relative_path) sound->setAudioAsset(std::string());
        }
    }
}

std::vector<AudioAssetEntry> AudioService::listAudios() const {
    namespace fs = std::filesystem;
    std::vector<AudioAssetEntry> entries;
    const std::string audio_dir = audioResourceDir();
    if (audio_dir.empty()) return entries;
    std::error_code ec;
    if (!fs::exists(fs::u8path(audio_dir), ec) || !fs::is_directory(fs::u8path(audio_dir), ec)) return entries;
    const std::string ext = core::audioAssetExtension();
    for (const auto& entry : fs::directory_iterator(fs::u8path(audio_dir), ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        if (lowerAscii(entry.path().extension().u8string()) != ext) continue;
        core::AudioAssetHeader header;
        std::string header_error;
        if (!core::readAudioAssetHeader(entry.path().u8string(), &header, &header_error)) continue;
        AudioAssetEntry item;
        item.relative_path =
            (fs::u8path(audioRelativeDir()) / fs::u8path(entry.path().filename().u8string())).generic_u8string();
        item.display_name = entry.path().stem().u8string();
        item.channels = header.channels;
        item.sample_rate = header.sample_rate;
        item.bits_per_sample = header.bits_per_sample;
        item.frame_count = header.frame_count;
        item.duration_seconds = header.sample_rate > 0
                                    ? static_cast<double>(header.frame_count) / static_cast<double>(header.sample_rate)
                                    : 0.0;
        entries.push_back(std::move(item));
    }
    std::sort(entries.begin(), entries.end(),
              [](const AudioAssetEntry& a, const AudioAssetEntry& b) { return a.display_name < b.display_name; });
    return entries;
}

std::vector<AudioAssetChoice> AudioService::audioChoices() const {
    const std::vector<std::string>& builtin_files = builtinAudioFiles();
    std::vector<AudioAssetChoice> choices;
    const std::vector<AudioAssetEntry> audios = listAudios();
    choices.reserve(audios.size() + builtin_files.size());
    for (const AudioAssetEntry& audio : audios) {
        AudioAssetChoice choice;
        choice.reference = audio.relative_path;
        char duration[32] = {};
        std::snprintf(duration, sizeof(duration), "%02d:%02d", static_cast<int>(audio.duration_seconds) / 60,
                      static_cast<int>(audio.duration_seconds) % 60);
        choice.label = std::string(pick("导入 · ", "Imported · ")) + audio.display_name + " [" + duration + "]";
        choice.name = audio.display_name;
        choice.detail = std::string(pick("导入 · ", "Imported · ")) + duration;
        choices.push_back(std::move(choice));
    }
    for (const std::string& name : builtin_files) {
        AudioAssetChoice choice;
        choice.reference = core::makeBuiltinAudioReference(name);
        choice.label = std::string(pick("内置 · ", "Built-in · ")) + name;
        choice.name = name;
        choice.detail = pick("内置", "Built-in");
        choices.push_back(std::move(choice));
    }
    return choices;
}

const std::vector<std::string>& AudioService::builtinAudioFiles() const {
    if (!builtin_files_loaded_) {
        builtin_files_cache_ = core::listBuiltinAudioFiles();
        builtin_files_loaded_ = true;
    }
    return builtin_files_cache_;
}

std::string AudioService::audioAssetLabel(const std::string& reference) const {
    if (reference.empty()) return pick("未选择音频", "No audio selected");
    if (core::isBuiltinAudioReference(reference)) {
        return std::string(pick("内置 · ", "Built-in · ")) + core::builtinAudioFileName(reference);
    }
    return reference;
}

bool AudioService::loadAsset(const std::string& relative_path, core::AudioAssetData* out, std::string* error) const {
    return core::loadAudioAsset(absolutePath(relative_path).u8string(), out, error);
}

bool AudioService::loadSourceAsset(const std::string& relative_path, core::AudioAssetData* out_source,
                                   core::AudioEditInfo* out_edit, std::string* error) const {
    return core::loadAudioAssetSource(absolutePath(relative_path).u8string(), out_source, out_edit, error);
}

bool AudioService::previewChoice(int index, std::string* error) {
    if (error) error->clear();
    if (index < 0) {
        stopPreview();
        return true;
    }
    const std::vector<AudioAssetChoice> choices = audioChoices();
    if (index >= static_cast<int>(choices.size())) {
        stopPreview();
        if (error) *error = pick("音频项不存在", "Audio item not found");
        return false;
    }
    const std::string& reference = choices[static_cast<size_t>(index)].reference;
    preview_player_.close();
    core::AudioAssetData data;
    if (core::isBuiltinAudioReference(reference)) {
        const std::string path = core::resolveBuiltinAudioPath(reference);
        if (path.empty() || !core::decodeAudioFile(path, &data, error)) {
            if (error && error->empty()) *error = pick("系统内置音频不存在", "Built-in audio not found");
            return false;
        }
    } else if (!loadAsset(reference, &data, error)) {
        return false;
    }
    if (!preview_player_.open(data, error)) return false;
    if (!preview_player_.play(error)) {
        preview_player_.close();
        return false;
    }
    return true;
}

void AudioService::stopPreview() {
    preview_player_.close();
}

}  // namespace editor
}  // namespace cec

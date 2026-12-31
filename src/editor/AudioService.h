#pragma once

#include <optional>
#include <filesystem>
#include <string>
#include <vector>

#include "audio/AudioAsset.h"
#include "editor/AudioPlayer.h"

namespace cec {
namespace editor {
  class EditorDocument;

struct EditorContext;

// 已导入音频条目：路径相对工程根目录，display_name 为不含后缀的音频名。
struct AudioAssetEntry {
    std::string relative_path;
    std::string display_name;
    int channels = 0;
    int sample_rate = 0;
    int bits_per_sample = 16;
    unsigned long long frame_count = 0;
    double duration_seconds = 0.0;
};

// 音源音频下拉候选项：reference 为 builtin:<文件名> 或已导入音频的工程相对路径。
struct AudioAssetChoice {
    std::string reference;
    std::string label;
    std::string name;
    std::string detail;
};

// 音频资产服务：导入多种音频源为统一 PCM16 的固定 .pdaudio、枚举音频并读取数据。
class AudioService {
public:
    void bindContext(EditorContext& ctx);

    // 音频目录（相对工程根目录，如 data/audio）与绝对目录。
    std::string audioRelativeDir() const;
    std::string audioResourceDir() const;
    std::filesystem::path absolutePath(const std::string& relative_path) const;
    bool exists(const std::string& relative_path) const;

    // 解码音频源文件并统一转换为 16 位 PCM。
    bool decodeImportAudio(const std::string& source_path, core::AudioAssetData* out_data, std::string* error) const;
    // 为导入音频生成不冲突的目标相对路径（不写文件）。
    std::string makeUniqueAudioPath(const std::string& source_path) const;
    // 写入统一 .pdaudio 文件并递增音频列表版本。
    bool commitAsset(const std::string& relative_path, const core::AudioAssetData& data, std::string* error);
    // 将原始 PCM 与剪辑参数写入同一个 .pdaudio 并递增音频列表版本。
    bool commitEditedAsset(const std::string& relative_path, const core::AudioAssetData& source,
                           const core::AudioEditInfo& edit, std::string* error);
    // 导入音频文件并转为固定 .pdaudio，返回相对路径（失败返回空并写 error）。
    std::string importAudio(const std::string& source_path, std::string* error);
    // 删除工程音频文件；内置音频只读，不能通过此接口删除。
    bool deleteAsset(const std::string& relative_path, std::string* error);
    // 统计当前地图中引用该音频的音源组件数量，用于删除前提示。
    int referenceCountInCurrentMap(const std::string& relative_path) const;
    // 清除当前地图中音源组件对该音频的引用。
    void clearReferencesInCurrentMap(const std::string& relative_path);
    // 列出工程音频目录下全部 .pdaudio。
    std::vector<AudioAssetEntry> listAudios() const;
    // 下拉列表候选项：已导入音频 + 系统内置音频（Windows Media）。
    std::vector<AudioAssetChoice> audioChoices() const;
    // 系统内置音频文件名列表（Windows Media，首次调用后缓存）。
    const std::vector<std::string>& builtinAudioFiles() const;
    // 当前引用在界面中的显示文本（内置音频显示文件名，导入音频显示工程路径）。
    std::string audioAssetLabel(const std::string& reference) const;
    bool loadAsset(const std::string& relative_path, core::AudioAssetData* out, std::string* error) const;
    // 读取音频文件内保存的完整原始 PCM 及其内嵌剪辑参数。
    bool loadSourceAsset(const std::string& relative_path, core::AudioAssetData* out_source,
                         core::AudioEditInfo* out_edit, std::string* error) const;
    // 试听 audioChoices() 中指定下标的音频；index 小于 0 时停止试听，成功返回 true 并写 error。
    bool previewChoice(int index, std::string* error);
    // 停止当前试听并释放试听播放器。
    void stopPreview();
    // 音频列表版本：导入后递增，供浏览器刷新列表。
    unsigned long long revision() const { return revision_; }

private:
    std::string projectRoot() const;
    std::string resourceDirName() const;

    struct Context {
        EditorDocument& document;
        explicit Context(EditorContext& ctx);
    };
    std::optional<Context> ctx_;
    unsigned long long revision_ = 1;
    AudioPlayer preview_player_;
    mutable std::vector<std::string> builtin_files_cache_;
    mutable bool builtin_files_loaded_ = false;
};

}  // namespace editor
}  // namespace cec

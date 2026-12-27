#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Export.h"

namespace cec {
namespace core {

// 音频资产数据：导入后统一为 16 位有符号 PCM（小端、多声道交错），保留源采样率与声道数。
struct AudioAssetData {
    int channels = 0;
    int sample_rate = 0;
    int bits_per_sample = 16;
    std::vector<std::int16_t> samples;

    unsigned long long frameCount() const {
        return channels > 0 ? static_cast<unsigned long long>(samples.size()) / static_cast<unsigned long long>(channels)
                            : 0ull;
    }
    double durationSeconds() const {
        return sample_rate > 0 ? static_cast<double>(frameCount()) / static_cast<double>(sample_rate) : 0.0;
    }
};

// .pdaudio 文件头信息（用于列表与快速校验，不读取 PCM 数据）。
struct AudioAssetHeader {
    int channels = 0;
    int sample_rate = 0;
    int bits_per_sample = 16;
    // 实际播放的帧数与数据字节数（已应用文件内的剪辑参数）。
    unsigned long long frame_count = 0;
    unsigned long long data_bytes = 0;
    // 文件内保存的完整原始 PCM 帧数与字节数。
    unsigned long long source_frame_count = 0;
    unsigned long long source_data_bytes = 0;
    bool edited = false;
};

// 音频剪辑参数：与原始 PCM 一起保存在同一个 .pdaudio 文件中，加载时生成实际播放数据。
struct AudioEditInfo {
    bool has_edit = false;
    unsigned long long start_frame = 0;
    unsigned long long end_frame = 0;
    float gain_db = 0.0f;
    unsigned int fade_in_frames = 0;
    unsigned int fade_out_frames = 0;
    bool normalize = false;
};

// 导入音频后统一使用的内部格式后缀。
CEC_CORE_API const char* audioAssetExtension();

// 是否为可尝试导入的音频源文件（按扩展名判断，支持 wav/mp3/flac/ogg/opus/m4a/aac/wma/aiff 等）。
CEC_CORE_API bool isSupportedAudioFile(const std::string& path);
// 系统内置音频引用（builtin:<文件名>）辅助：判定、生成、提取文件名与解析为 Windows Media 实际路径。
CEC_CORE_API bool isBuiltinAudioReference(const std::string& reference);
CEC_CORE_API std::string makeBuiltinAudioReference(const std::string& file_name);
CEC_CORE_API std::string builtinAudioFileName(const std::string& reference);
CEC_CORE_API std::string resolveBuiltinAudioPath(const std::string& reference);
CEC_CORE_API std::vector<std::string> listBuiltinAudioFiles();

// 解码多种音频源文件并统一转换为 16 位 PCM；WAV 走内置解析，其余格式通过系统媒体基础解码。
CEC_CORE_API bool decodeAudioFile(const std::string& path, AudioAssetData* out, std::string* error);

// 写入/读取固定 .pdaudio 音频资产（保存成功后自动递增音频资产内容版本）。
CEC_CORE_API bool saveAudioAsset(const std::string& path, const AudioAssetData& data, std::string* error);
// 将完整原始 PCM 与剪辑参数合并在同一个 .pdaudio 中保存。
CEC_CORE_API bool saveAudioAssetWithEdit(const std::string& path, const AudioAssetData& source,
                                         const AudioEditInfo& edit, std::string* error);
// 读取实际播放数据（已应用 .pdaudio 内保存的剪辑参数）。
CEC_CORE_API bool loadAudioAsset(const std::string& path, AudioAssetData* out, std::string* error);
// 读取完整原始 PCM 及其内嵌剪辑参数，供音频编辑器继续调整。
CEC_CORE_API bool loadAudioAssetSource(const std::string& path, AudioAssetData* out_source, AudioEditInfo* out_edit,
                                       std::string* error);
// 将剪辑参数应用到原始 PCM，生成实际播放数据。
CEC_CORE_API bool applyAudioEdit(const AudioAssetData& source, const AudioEditInfo& edit, AudioAssetData* out,
                                 std::string* error);
CEC_CORE_API bool readAudioAssetHeader(const std::string& path, AudioAssetHeader* out, std::string* error);

// 音频资产内容版本：导入/保存后递增，供列表与后续资源缓存刷新。
CEC_CORE_API unsigned long long audioAssetRevision();
CEC_CORE_API void invalidateAudioAssets();

}  // namespace core
}  // namespace cec

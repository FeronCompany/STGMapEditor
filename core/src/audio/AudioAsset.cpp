#include "audio/AudioAsset.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace cec {
namespace core {

namespace detail_audio_asset {

constexpr unsigned char kMagic[4] = {'P', 'D', 'A', 'U'};
constexpr unsigned int kVersion = 2;
constexpr size_t kHeaderSize = 40;
constexpr size_t kEditHeaderSize = 48;
constexpr size_t kEditedHeaderSize = kHeaderSize + kEditHeaderSize;
constexpr unsigned int kEditHeaderVersion = 1;
constexpr unsigned int kEditFlagHasEdit = 1u;
constexpr unsigned int kEditFlagNormalize = 2u;
constexpr double kNormalizePeak = 0.891251;
constexpr unsigned int kChannelsMax = 32;
constexpr unsigned int kSampleRateMin = 1000;
constexpr unsigned int kSampleRateMax = 768000;
constexpr unsigned long long kMaxFrames = 100000000ull;
constexpr unsigned long long kMaxDataBytes = 1024ull * 1024ull * 1024ull;
constexpr char kBuiltinReferencePrefix[] = "builtin:";

std::atomic<unsigned long long> g_audio_revision{1};

void setError(std::string* error, const std::string& message) {
    if (error) *error = message;
}

std::string lowerAscii(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

void writeU32(unsigned char* out, unsigned int value) {
    out[0] = static_cast<unsigned char>(value & 0xFFu);
    out[1] = static_cast<unsigned char>((value >> 8) & 0xFFu);
    out[2] = static_cast<unsigned char>((value >> 16) & 0xFFu);
    out[3] = static_cast<unsigned char>((value >> 24) & 0xFFu);
}

unsigned int readU32(const unsigned char* in) {
    return static_cast<unsigned int>(in[0]) | (static_cast<unsigned int>(in[1]) << 8) |
           (static_cast<unsigned int>(in[2]) << 16) | (static_cast<unsigned int>(in[3]) << 24);
}

void writeU64(unsigned char* out, unsigned long long value) {
    for (int i = 0; i < 8; ++i) out[i] = static_cast<unsigned char>((value >> (i * 8)) & 0xFFull);
}

unsigned long long readU64(const unsigned char* in) {
    unsigned long long value = 0;
    for (int i = 0; i < 8; ++i) value |= static_cast<unsigned long long>(in[i]) << (i * 8);
    return value;
}

void writeF32(unsigned char* out, float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    writeU32(out, bits);
}

float readF32(const unsigned char* in) {
    const std::uint32_t bits = readU32(in);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool validFormat(int channels, int sample_rate, int bits) {
    return channels >= 1 && channels <= static_cast<int>(kChannelsMax) && sample_rate >= static_cast<int>(kSampleRateMin) &&
           sample_rate <= static_cast<int>(kSampleRateMax) && bits == 16;
}

unsigned short readU16(const unsigned char* in) {
    return static_cast<unsigned short>(static_cast<unsigned short>(in[0]) |
                                       (static_cast<unsigned short>(in[1]) << 8));
}

std::int16_t clampSample(long long value) {
    if (value < -32768) return static_cast<std::int16_t>(-32768);
    if (value > 32767) return static_cast<std::int16_t>(32767);
    return static_cast<std::int16_t>(value);
}

std::int16_t floatToPcm16(double value) {
    const double clamped = std::clamp(value, -1.0, 1.0);
    return clampSample(static_cast<long long>(std::llround(clamped * 32767.0)));
}

struct WavFormat {
    unsigned int format_tag = 0;
    unsigned int channels = 0;
    unsigned int sample_rate = 0;
    unsigned int block_align = 0;
    unsigned int bits = 0;
};

bool parseWavFormat(const unsigned char* chunk, size_t bytes, WavFormat* out) {
    if (!out || bytes < 16) return false;
    WavFormat format;
    format.format_tag = readU16(chunk);
    format.channels = readU16(chunk + 2);
    format.sample_rate = readU32(chunk + 4);
    format.block_align = readU16(chunk + 12);
    format.bits = readU16(chunk + 14);
    if (format.format_tag == 0xFFFEu && bytes >= 40) {
        format.format_tag = readU16(chunk + 24);
    }
    if (format.channels < 1 || format.channels > kChannelsMax || format.sample_rate < kSampleRateMin ||
        format.sample_rate > kSampleRateMax) {
        return false;
    }
    if (format.format_tag == 1u) {
        if (format.bits != 8 && format.bits != 16 && format.bits != 24 && format.bits != 32) return false;
    } else if (format.format_tag == 3u) {
        if (format.bits != 32 && format.bits != 64) return false;
    } else {
        return false;
    }
    const unsigned int bytes_per_sample = format.bits / 8u;
    if (format.block_align < format.channels * bytes_per_sample) return false;
    *out = format;
    return true;
}

bool decodeWavSample(const unsigned char* source, const WavFormat& format, std::int16_t* out) {
    if (format.format_tag == 3u) {
        if (format.bits == 32) {
            float value = 0.0f;
            std::memcpy(&value, source, sizeof(value));
            *out = floatToPcm16(static_cast<double>(value));
        } else {
            double value = 0.0;
            std::memcpy(&value, source, sizeof(value));
            *out = floatToPcm16(value);
        }
        return true;
    }
    if (format.bits == 8) {
        *out = static_cast<std::int16_t>((static_cast<int>(source[0]) - 128) * 256);
        return true;
    }
    if (format.bits == 16) {
        *out = static_cast<std::int16_t>(static_cast<unsigned short>(source[0]) |
                                         (static_cast<unsigned short>(source[1]) << 8));
        return true;
    }
    if (format.bits == 24) {
        long long value = static_cast<long long>(source[0]) | (static_cast<long long>(source[1]) << 8) |
                          (static_cast<long long>(source[2]) << 16);
        if (value & 0x800000ll) value |= ~0xFFFFFFll;
        *out = clampSample((value + 128) >> 8);
        return true;
    }
    if (format.bits == 32) {
        const std::uint32_t bits = static_cast<std::uint32_t>(source[0]) |
                                   (static_cast<std::uint32_t>(source[1]) << 8) |
                                   (static_cast<std::uint32_t>(source[2]) << 16) |
                                   (static_cast<std::uint32_t>(source[3]) << 24);
        std::int32_t value = 0;
        std::memcpy(&value, &bits, sizeof(value));
        *out = clampSample((static_cast<long long>(value) + 32768ll) >> 16);
        return true;
    }
    return false;
}

bool decodeWavBytes(const std::vector<unsigned char>& bytes, AudioAssetData* out, std::string* error) {
    if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
        std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        setError(error, "not a RIFF/WAVE file");
        return false;
    }
    bool has_format = false;
    WavFormat format;
    const unsigned char* data = nullptr;
    size_t data_bytes = 0;
    size_t offset = 12;
    while (offset + 8 <= bytes.size()) {
        const unsigned char* chunk = bytes.data() + offset;
        const unsigned int size = readU32(chunk + 4);
        const size_t body = offset + 8;
        if (body > bytes.size() || size > bytes.size() - body) return false;
        if (std::memcmp(chunk, "fmt ", 4) == 0) {
            if (!parseWavFormat(bytes.data() + body, size, &format)) return false;
            has_format = true;
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            data = bytes.data() + body;
            data_bytes = size;
        }
        offset = body + size + (size & 1u);
    }
    if (!has_format || !data) return false;
    const unsigned long long frames = static_cast<unsigned long long>(data_bytes) / format.block_align;
    if (frames > kMaxFrames || frames * format.channels > kMaxDataBytes / sizeof(std::int16_t)) return false;
    AudioAssetData result;
    result.channels = static_cast<int>(format.channels);
    result.sample_rate = static_cast<int>(format.sample_rate);
    result.bits_per_sample = 16;
    result.samples.resize(static_cast<size_t>(frames * format.channels));
    const unsigned int bytes_per_sample = format.bits / 8u;
    size_t cursor = 0;
    for (unsigned long long frame = 0; frame < frames; ++frame) {
        const unsigned char* frame_data = data + frame * format.block_align;
        for (unsigned int channel = 0; channel < format.channels; ++channel) {
            if (!decodeWavSample(frame_data + channel * bytes_per_sample, format, &result.samples[cursor++])) {
                return false;
            }
        }
    }
    *out = std::move(result);
    return true;
}

bool readWholeFile(const std::string& path, std::vector<unsigned char>* out) {
    if (!out) return false;
    std::ifstream file(std::filesystem::u8path(path), std::ios::binary | std::ios::ate);
    if (!file.is_open()) return false;
    const std::streamoff length = file.tellg();
    if (length < 0 || static_cast<unsigned long long>(length) > kMaxDataBytes) return false;
    file.seekg(0);
    out->resize(static_cast<size_t>(length));
    if (length > 0) file.read(reinterpret_cast<char*>(out->data()), length);
    return file.good() || file.eof();
}

struct MediaFoundationScope {
    bool mf_started = false;
    bool com_initialized = false;

    MediaFoundationScope() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        com_initialized = SUCCEEDED(com);
        mf_started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_FULL));
    }
    ~MediaFoundationScope() {
        if (mf_started) MFShutdown();
        if (com_initialized) CoUninitialize();
    }
    MediaFoundationScope(const MediaFoundationScope&) = delete;
    MediaFoundationScope& operator=(const MediaFoundationScope&) = delete;
};

std::string hresultText(unsigned long code) {
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%08lX", code);
    return buffer;
}

bool setPcmOutputType(IMFSourceReader* reader, bool include_bits) {
    Microsoft::WRL::ComPtr<IMFMediaType> wanted;
    if (FAILED(MFCreateMediaType(&wanted))) return false;
    if (FAILED(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio))) return false;
    if (FAILED(wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM))) return false;
    if (include_bits && FAILED(wanted->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16u))) return false;
    return SUCCEEDED(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, wanted.Get()));
}

bool appendPcmBuffer(const unsigned char* data, size_t bytes, int channels, int bits, bool is_float,
                     std::vector<unsigned char>* pending, AudioAssetData* out, std::string* error) {
    if (!data || bytes == 0) return true;
    if (!is_float && bits < 8) return false;
    const int bytes_per_sample = bits / 8;
    const size_t frame_bytes = static_cast<size_t>(channels) * static_cast<size_t>(bytes_per_sample);
    if (bytes_per_sample <= 0 || frame_bytes == 0) return false;
    pending->insert(pending->end(), data, data + bytes);
    const size_t complete = pending->size() / frame_bytes * frame_bytes;
    if (complete == 0) return true;
    const unsigned long long frames = static_cast<unsigned long long>(complete / frame_bytes);
    const unsigned long long existing_frames = static_cast<unsigned long long>(out->samples.size()) /
                                               static_cast<unsigned long long>(channels);
    if (existing_frames + frames > kMaxFrames ||
        (existing_frames + frames) * static_cast<unsigned long long>(channels) > kMaxDataBytes / sizeof(std::int16_t)) {
        setError(error, "audio resource budget exceeded");
        return false;
    }
    if (is_float || bits == 8 || bits == 16 || bits == 24 || bits == 32) {
        const size_t samples = complete / static_cast<size_t>(bytes_per_sample);
        out->samples.reserve(out->samples.size() + samples);
        if (is_float) {
            for (size_t i = 0; i < samples; ++i) {
                const unsigned char* sample = pending->data() + i * static_cast<size_t>(bytes_per_sample);
                if (bits == 32) {
                    float value = 0.0f;
                    std::memcpy(&value, sample, sizeof(value));
                    out->samples.push_back(floatToPcm16(static_cast<double>(value)));
                } else if (bits == 64) {
                    double value = 0.0;
                    std::memcpy(&value, sample, sizeof(value));
                    out->samples.push_back(floatToPcm16(value));
                } else {
                    return false;
                }
            }
        } else if (bits == 8) {
            for (size_t i = 0; i < samples; ++i) {
                out->samples.push_back(static_cast<std::int16_t>((static_cast<int>(pending->data()[i]) - 128) * 256));
            }
        } else if (bits == 16) {
            out->samples.resize(out->samples.size() + samples);
            std::memcpy(out->samples.data() + out->samples.size() - samples, pending->data(), samples * 2);
        } else if (bits == 24) {
            for (size_t i = 0; i < samples; ++i) {
                const unsigned char* sample = pending->data() + i * 3;
                long long value = static_cast<long long>(sample[0]) | (static_cast<long long>(sample[1]) << 8) |
                                  (static_cast<long long>(sample[2]) << 16);
                if (value & 0x800000ll) value |= ~0xFFFFFFll;
                out->samples.push_back(clampSample((value + 128) >> 8));
            }
        } else {
            for (size_t i = 0; i < samples; ++i) {
                const unsigned char* sample = pending->data() + i * 4;
                const std::uint32_t raw = static_cast<std::uint32_t>(sample[0]) |
                                          (static_cast<std::uint32_t>(sample[1]) << 8) |
                                          (static_cast<std::uint32_t>(sample[2]) << 16) |
                                          (static_cast<std::uint32_t>(sample[3]) << 24);
                std::int32_t value = 0;
                std::memcpy(&value, &raw, sizeof(value));
                out->samples.push_back(clampSample((static_cast<long long>(value) + 32768ll) >> 16));
            }
        }
    } else {
        return false;
    }
    pending->erase(pending->begin(), pending->begin() + static_cast<std::ptrdiff_t>(complete));
    return true;
}

bool decodeWithMediaFoundation(const std::string& path, AudioAssetData* out, std::string* error) {
    MediaFoundationScope scope;
    if (!scope.mf_started) {
        setError(error, "Media Foundation unavailable");
        return false;
    }
    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    Microsoft::WRL::ComPtr<IMFByteStream> stream;
    HRESULT hr = MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE,
                              wide_path.c_str(), &stream);
    if (FAILED(hr) || !stream) {
        setError(error, "cannot open audio file: " + path + " (" + hresultText(static_cast<unsigned long>(hr)) + ")");
        return false;
    }
    Microsoft::WRL::ComPtr<IMFSourceReader> reader;
    hr = MFCreateSourceReaderFromByteStream(stream.Get(), nullptr, &reader);
    if (FAILED(hr) || !reader) {
        setError(error, "cannot create audio reader: " + path + " (" + hresultText(static_cast<unsigned long>(hr)) + ")");
        return false;
    }
    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
    if (!setPcmOutputType(reader.Get(), true) && !setPcmOutputType(reader.Get(), false)) {
        setError(error, "audio decode format is not supported: " + path);
        return false;
    }
    Microsoft::WRL::ComPtr<IMFMediaType> actual;
    hr = reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &actual);
    if (FAILED(hr) || !actual) {
        setError(error, "cannot read decoded audio format: " + path);
        return false;
    }
    UINT32 channels = 0, sample_rate = 0, bits = 0;
    actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
    actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sample_rate);
    if (FAILED(actual->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits))) bits = 16;
    GUID subtype = {};
    actual->GetGUID(MF_MT_SUBTYPE, &subtype);
    const bool is_float = subtype == MFAudioFormat_Float;
    if (!is_float && subtype != MFAudioFormat_PCM) {
        setError(error, "decoded audio is not PCM: " + path);
        return false;
    }
    if (channels < 1 || channels > kChannelsMax || sample_rate < kSampleRateMin || sample_rate > kSampleRateMax) {
        setError(error, "unsupported audio channel count or sample rate: " + path);
        return false;
    }
    AudioAssetData result;
    result.channels = static_cast<int>(channels);
    result.sample_rate = static_cast<int>(sample_rate);
    result.bits_per_sample = 16;
    std::vector<unsigned char> pending;
    for (;;) {
        DWORD flags = 0;
        LONGLONG timestamp = 0;
        Microsoft::WRL::ComPtr<IMFSample> sample;
        hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, &timestamp,
                                &sample);
        if (FAILED(hr)) {
            setError(error, "audio decode failed: " + path + " (" + hresultText(static_cast<unsigned long>(hr)) + ")");
            return false;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (flags & MF_SOURCE_READERF_STREAMTICK) continue;
        if (!sample) continue;
        Microsoft::WRL::ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) || !buffer) {
            setError(error, "audio buffer conversion failed: " + path);
            return false;
        }
        BYTE* locked = nullptr;
        DWORD max_length = 0, length = 0;
        if (FAILED(buffer->Lock(&locked, &max_length, &length))) {
            setError(error, "audio buffer lock failed: " + path);
            return false;
        }
        const bool appended = appendPcmBuffer(locked, length, static_cast<int>(channels), static_cast<int>(bits),
                                              is_float, &pending, &result, error);
        buffer->Unlock();
        if (!appended) {
            if (error && error->empty()) *error = "audio sample conversion failed: " + path;
            return false;
        }
    }
    if (result.samples.empty()) {
        setError(error, "audio file contains no samples: " + path);
        return false;
    }
    *out = std::move(result);
    return true;
}

bool writeBytes(FILE* file, const void* data, size_t bytes) {
    if (bytes == 0) return true;
    return std::fwrite(data, 1, bytes, file) == bytes;
}

bool readBytes(FILE* file, void* data, size_t bytes) {
    if (bytes == 0) return true;
    return std::fread(data, 1, bytes, file) == bytes;
}

bool parseHeader(const unsigned char* header, const std::string& path, AudioAssetHeader* out, std::string* error) {
    if (std::memcmp(header, kMagic, sizeof(kMagic)) != 0) {
        setError(error, "invalid audio asset magic: " + path);
        return false;
    }
    const unsigned int version = readU32(header + 4);
    if (version != kVersion) {
        setError(error, "unsupported audio asset version: " + path);
        return false;
    }
    AudioAssetHeader result;
    result.channels = static_cast<int>(readU32(header + 8));
    result.sample_rate = static_cast<int>(readU32(header + 12));
    result.bits_per_sample = static_cast<int>(readU32(header + 16));
    const unsigned int reserved = readU32(header + 20);
    result.frame_count = readU64(header + 24);
    result.data_bytes = readU64(header + 32);
    result.source_frame_count = result.frame_count;
    result.source_data_bytes = result.data_bytes;
    result.edited = false;
    if (reserved != 0 || !validFormat(result.channels, result.sample_rate, result.bits_per_sample) ||
        result.frame_count > kMaxFrames || result.data_bytes > kMaxDataBytes) {
        setError(error, "invalid audio asset header: " + path);
        return false;
    }
    const unsigned long long expected =
        result.frame_count * static_cast<unsigned long long>(result.channels) * sizeof(std::int16_t);
    if (result.data_bytes != expected) {
        setError(error, "audio asset data length mismatch: " + path);
        return false;
    }
    if (out) *out = result;
    return true;
}

void writeEditHeader(unsigned char* out, const AudioEditInfo& edit) {
    std::memset(out, 0, kEditHeaderSize);
    writeU32(out, kEditHeaderVersion);
    unsigned int flags = 0;
    if (edit.has_edit) flags |= kEditFlagHasEdit;
    if (edit.normalize) flags |= kEditFlagNormalize;
    writeU32(out + 4, flags);
    writeU64(out + 8, edit.start_frame);
    writeU64(out + 16, edit.end_frame);
    writeF32(out + 24, edit.gain_db);
    writeU32(out + 28, edit.fade_in_frames);
    writeU32(out + 32, edit.fade_out_frames);
}

bool parseEditHeader(const unsigned char* in, unsigned long long source_frames, const std::string& path,
                     AudioEditInfo* out, std::string* error) {
    if (readU32(in) != kEditHeaderVersion) {
        setError(error, "unsupported audio edit header version: " + path);
        return false;
    }
    const unsigned int flags = readU32(in + 4);
    if ((flags & ~(kEditFlagHasEdit | kEditFlagNormalize)) != 0) {
        setError(error, "invalid audio edit flags: " + path);
        return false;
    }
    AudioEditInfo edit;
    edit.has_edit = (flags & kEditFlagHasEdit) != 0;
    edit.normalize = (flags & kEditFlagNormalize) != 0;
    edit.start_frame = readU64(in + 8);
    edit.end_frame = readU64(in + 16);
    edit.gain_db = readF32(in + 24);
    edit.fade_in_frames = readU32(in + 28);
    edit.fade_out_frames = readU32(in + 32);
    if (!std::isfinite(edit.gain_db)) {
        setError(error, "invalid audio edit gain: " + path);
        return false;
    }
    if (!edit.has_edit) {
        edit.start_frame = 0;
        edit.end_frame = source_frames;
        edit.gain_db = 0.0f;
        edit.fade_in_frames = 0;
        edit.fade_out_frames = 0;
        edit.normalize = false;
    } else if (edit.start_frame >= edit.end_frame || edit.end_frame > source_frames) {
        setError(error, "invalid audio edit range: " + path);
        return false;
    }
    if (out) *out = edit;
    return true;
}

bool editIsNeutral(const AudioEditInfo& edit, unsigned long long source_frames) {
    if (!edit.has_edit) return true;
    return edit.start_frame == 0 && edit.end_frame == source_frames && std::fabs(edit.gain_db) < 1e-9f &&
           edit.fade_in_frames == 0 && edit.fade_out_frames == 0 && !edit.normalize;
}

}  // namespace detail_audio_asset
using namespace detail_audio_asset;

const char* audioAssetExtension() { return ".pdaudio"; }

bool isSupportedAudioFile(const std::string& path) {
    static const std::set<std::string> extensions = {".wav",  ".wave", ".mp3", ".flac", ".ogg", ".oga",
                                                     ".opus", ".m4a",  ".aac", ".wma",  ".aif", ".aiff"};
    return extensions.count(lowerAscii(std::filesystem::u8path(path).extension().u8string())) > 0;
}

bool isBuiltinAudioReference(const std::string& reference) {
    return reference.rfind(kBuiltinReferencePrefix, 0) == 0;
}

std::string makeBuiltinAudioReference(const std::string& file_name) {
    return std::string(kBuiltinReferencePrefix) + file_name;
}

std::string builtinAudioFileName(const std::string& reference) {
    if (!isBuiltinAudioReference(reference)) return std::string();
    return reference.substr(sizeof(kBuiltinReferencePrefix) - 1);
}

std::string resolveBuiltinAudioPath(const std::string& reference) {
    if (!isBuiltinAudioReference(reference)) return std::string();
    const std::string name = builtinAudioFileName(reference);
    if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\:") != std::string::npos) {
        return std::string();
    }
    wchar_t windows_dir[MAX_PATH] = {};
    const UINT length = GetWindowsDirectoryW(windows_dir, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return std::string();
    std::error_code ec;
    const std::filesystem::path path =
        std::filesystem::path(std::wstring(windows_dir, length)) / L"Media" / std::filesystem::u8path(name);
    if (!std::filesystem::is_regular_file(path, ec)) return std::string();
    return path.u8string();
}

std::vector<std::string> listBuiltinAudioFiles() {
    std::vector<std::string> files;
    wchar_t windows_dir[MAX_PATH] = {};
    const UINT length = GetWindowsDirectoryW(windows_dir, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return files;
    std::error_code ec;
    const std::filesystem::path media_dir =
        std::filesystem::path(std::wstring(windows_dir, length)) / L"Media";
    for (std::filesystem::directory_iterator it(media_dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string name = it->path().filename().u8string();
        if (name.empty() || name[0] == '.') continue;
        if (!isSupportedAudioFile(name)) continue;
        files.push_back(name);
    }
    std::sort(files.begin(), files.end());
    return files;
}

unsigned long long audioAssetRevision() { return g_audio_revision.load(); }

void invalidateAudioAssets() { g_audio_revision.fetch_add(1); }

bool decodeAudioFile(const std::string& path, AudioAssetData* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid audio decode output");
        return false;
    }
    std::ifstream probe(std::filesystem::u8path(path), std::ios::binary);
    if (!probe.is_open()) {
        setError(error, "audio file not found or unreadable: " + path);
        return false;
    }
    char prefix[12] = {};
    probe.read(prefix, sizeof(prefix));
    const bool is_wav = probe.gcount() == static_cast<std::streamsize>(sizeof(prefix)) &&
                        std::memcmp(prefix, "RIFF", 4) == 0 && std::memcmp(prefix + 8, "WAVE", 4) == 0;
    probe.close();
    if (is_wav) {
        std::vector<unsigned char> bytes;
        if (readWholeFile(path, &bytes)) {
            std::string wav_error;
            if (decodeWavBytes(bytes, out, &wav_error)) return true;
        }
    }
    return decodeWithMediaFoundation(path, out, error);
}

bool saveAudioAsset(const std::string& path, const AudioAssetData& data, std::string* error) {
    return saveAudioAssetWithEdit(path, data, AudioEditInfo{}, error);
}

bool readAudioAssetHeader(const std::string& path, AudioAssetHeader* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid audio header output");
        return false;
    }
    FILE* file = nullptr;
    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide_path.c_str(), L"rb") != 0 || !file) {
        setError(error, "cannot open audio asset: " + path);
        return false;
    }
    unsigned char header[kHeaderSize] = {};
    const bool read_ok = std::fread(header, 1, sizeof(header), file) == sizeof(header);
    if (!read_ok) {
        std::fclose(file);
        setError(error, "truncated audio asset header: " + path);
        return false;
    }
    AudioAssetHeader parsed;
    if (!parseHeader(header, path, &parsed, error)) {
        std::fclose(file);
        return false;
    }
    AudioEditInfo edit;
    edit.end_frame = parsed.source_frame_count;
    unsigned char edit_header[kEditHeaderSize] = {};
    if (std::fread(edit_header, 1, sizeof(edit_header), file) != sizeof(edit_header)) {
        std::fclose(file);
        setError(error, "truncated audio edit header: " + path);
        return false;
    }
    if (!parseEditHeader(edit_header, parsed.source_frame_count, path, &edit, error)) {
        std::fclose(file);
        return false;
    }
    std::fseek(file, 0, SEEK_END);
    const long long file_size = _ftelli64(file);
    std::fclose(file);
    if (file_size < 0 ||
        static_cast<unsigned long long>(file_size) != kEditedHeaderSize + parsed.source_data_bytes) {
        setError(error, "audio asset length mismatch: " + path);
        return false;
    }
    AudioAssetHeader result = parsed;
    if (edit.has_edit) {
        const unsigned long long frames = edit.end_frame - edit.start_frame;
        result.frame_count = frames;
        result.data_bytes = frames * static_cast<unsigned long long>(parsed.channels) * sizeof(std::int16_t);
        result.edited = true;
    }
    *out = result;
    return true;
}

bool loadAudioAsset(const std::string& path, AudioAssetData* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid audio asset output");
        return false;
    }
    AudioAssetData source;
    AudioEditInfo edit;
    if (!loadAudioAssetSource(path, &source, &edit, error)) return false;
    return applyAudioEdit(source, edit, out, error);
}

bool saveAudioAssetWithEdit(const std::string& path, const AudioAssetData& source, const AudioEditInfo& edit,
                            std::string* error) {
    if (error) error->clear();
    if (path.empty()) {
        setError(error, "audio asset path is empty");
        return false;
    }
    if (!validFormat(source.channels, source.sample_rate, source.bits_per_sample)) {
        setError(error, "Invalid audio asset format");
        return false;
    }
    const unsigned long long frames = source.frameCount();
    if (frames > kMaxFrames || source.samples.size() % static_cast<size_t>(source.channels) != 0) {
        setError(error, "Invalid audio sample count");
        return false;
    }
    const unsigned long long data_bytes = static_cast<unsigned long long>(source.samples.size()) * sizeof(std::int16_t);
    if (data_bytes > kMaxDataBytes) {
        setError(error, "Audio asset resource budget exceeded");
        return false;
    }
    AudioEditInfo safe = edit;
    if (safe.has_edit) {
        if (safe.start_frame >= safe.end_frame || safe.end_frame > frames) {
            setError(error, "Invalid audio edit range");
            return false;
        }
        if (!std::isfinite(safe.gain_db)) {
            setError(error, "Invalid audio edit gain");
            return false;
        }
        const unsigned long long effective_frames = safe.end_frame - safe.start_frame;
        safe.fade_in_frames =
            static_cast<unsigned int>(std::min<unsigned long long>(safe.fade_in_frames, effective_frames));
        safe.fade_out_frames =
            static_cast<unsigned int>(std::min<unsigned long long>(safe.fade_out_frames, effective_frames));
    } else {
        safe.start_frame = 0;
        safe.end_frame = frames;
        safe.gain_db = 0.0f;
        safe.fade_in_frames = 0;
        safe.fade_out_frames = 0;
        safe.normalize = false;
    }
    unsigned char header[kHeaderSize] = {};
    std::memcpy(header, kMagic, sizeof(kMagic));
    writeU32(header + 4, kVersion);
    writeU32(header + 8, static_cast<unsigned int>(source.channels));
    writeU32(header + 12, static_cast<unsigned int>(source.sample_rate));
    writeU32(header + 16, static_cast<unsigned int>(source.bits_per_sample));
    writeU32(header + 20, 0u);
    writeU64(header + 24, frames);
    writeU64(header + 32, data_bytes);
    unsigned char edit_header[kEditHeaderSize] = {};
    writeEditHeader(edit_header, safe);
    FILE* file = nullptr;
    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide_path.c_str(), L"wb") != 0 || !file) {
        setError(error, "cannot create audio asset: " + path);
        return false;
    }
    const bool ok = writeBytes(file, header, sizeof(header)) && writeBytes(file, edit_header, sizeof(edit_header)) &&
                    writeBytes(file, source.samples.empty() ? nullptr : source.samples.data(),
                               source.samples.size() * sizeof(std::int16_t));
    if (file) std::fclose(file);
    if (!ok) {
        setError(error, "failed to write audio asset: " + path);
        return false;
    }
    g_audio_revision.fetch_add(1);
    return true;
}

bool loadAudioAssetSource(const std::string& path, AudioAssetData* out_source, AudioEditInfo* out_edit,
                          std::string* error) {
    if (error) error->clear();
    if (!out_source || !out_edit) {
        setError(error, "invalid audio source output");
        return false;
    }
    FILE* file = nullptr;
    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide_path.c_str(), L"rb") != 0 || !file) {
        setError(error, "cannot open audio asset: " + path);
        return false;
    }
    unsigned char header[kHeaderSize] = {};
    if (std::fread(header, 1, sizeof(header), file) != sizeof(header)) {
        std::fclose(file);
        setError(error, "truncated audio asset header: " + path);
        return false;
    }
    AudioAssetHeader parsed;
    if (!parseHeader(header, path, &parsed, error)) {
        std::fclose(file);
        return false;
    }
    AudioEditInfo edit;
    edit.start_frame = 0;
    edit.end_frame = parsed.source_frame_count;
    unsigned char edit_header[kEditHeaderSize] = {};
    if (std::fread(edit_header, 1, sizeof(edit_header), file) != sizeof(edit_header)) {
        std::fclose(file);
        setError(error, "truncated audio edit header: " + path);
        return false;
    }
    if (!parseEditHeader(edit_header, parsed.source_frame_count, path, &edit, error)) {
        std::fclose(file);
        return false;
    }
    std::fseek(file, 0, SEEK_END);
    const long long file_size = _ftelli64(file);
    std::fseek(file, 0, SEEK_SET);
    if (file_size < 0 ||
        static_cast<unsigned long long>(file_size) != kEditedHeaderSize + parsed.source_data_bytes) {
        std::fclose(file);
        setError(error, "audio asset length mismatch: " + path);
        return false;
    }
    std::fseek(file, static_cast<long>(kEditedHeaderSize), SEEK_SET);
    AudioAssetData result;
    result.channels = parsed.channels;
    result.sample_rate = parsed.sample_rate;
    result.bits_per_sample = 16;
    result.samples.resize(static_cast<size_t>(parsed.source_data_bytes / sizeof(std::int16_t)));
    const bool ok = readBytes(file, result.samples.empty() ? nullptr : result.samples.data(),
                              static_cast<size_t>(parsed.source_data_bytes));
    std::fclose(file);
    if (!ok) {
        setError(error, "truncated audio asset data: " + path);
        return false;
    }
    *out_source = std::move(result);
    *out_edit = edit;
    return true;
}

bool applyAudioEdit(const AudioAssetData& source, const AudioEditInfo& edit, AudioAssetData* out,
                    std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid audio edit output");
        return false;
    }
    if (source.channels <= 0 || source.channels > static_cast<int>(kChannelsMax) || source.sample_rate <= 0 ||
        source.bits_per_sample != 16 ||
        source.samples.size() % static_cast<size_t>(source.channels) != 0) {
        setError(error, "Invalid audio edit source");
        return false;
    }
    const unsigned long long frames = source.frameCount();
    if (frames == 0 || frames > kMaxFrames) {
        setError(error, "Invalid audio edit frames");
        return false;
    }
    if (!edit.has_edit || editIsNeutral(edit, frames)) {
        *out = source;
        return true;
    }
    if (edit.start_frame >= edit.end_frame || edit.end_frame > frames || !std::isfinite(edit.gain_db)) {
        setError(error, "Invalid audio edit parameters");
        return false;
    }
    const std::size_t channels = static_cast<std::size_t>(source.channels);
    const std::size_t start_frame = static_cast<std::size_t>(edit.start_frame);
    const std::size_t end_frame = static_cast<std::size_t>(edit.end_frame);
    const std::size_t edit_frames = end_frame - start_frame;
    const bool trim_only = std::fabs(edit.gain_db) < 1e-9f && edit.fade_in_frames == 0 &&
                           edit.fade_out_frames == 0 && !edit.normalize;
    if (trim_only) {
        out->channels = source.channels;
        out->sample_rate = source.sample_rate;
        out->bits_per_sample = 16;
        out->samples.resize(edit_frames * channels);
        std::memcpy(out->samples.data(), source.samples.data() + start_frame * channels,
                    edit_frames * channels * sizeof(std::int16_t));
        return true;
    }
    double peak = 0.0;
    for (std::size_t frame = start_frame; frame < end_frame; ++frame) {
        for (std::size_t channel = 0; channel < channels; ++channel) {
            const double value =
                static_cast<double>(source.samples[frame * channels + channel]) / 32768.0;
            peak = std::max(peak, std::fabs(value));
        }
    }
    double scale = 1.0;
    if (edit.normalize && peak > 1e-9) scale = kNormalizePeak / peak;
    scale *= std::pow(10.0, static_cast<double>(edit.gain_db) / 20.0);
    const std::size_t fade_in_frames =
        std::min(static_cast<std::size_t>(edit.fade_in_frames), edit_frames);
    const std::size_t fade_out_frames =
        std::min(static_cast<std::size_t>(edit.fade_out_frames), edit_frames);
    out->channels = source.channels;
    out->sample_rate = source.sample_rate;
    out->bits_per_sample = 16;
    out->samples.resize(edit_frames * channels);
    for (std::size_t frame = 0; frame < edit_frames; ++frame) {
        double fade = 1.0;
        if (fade_in_frames > 0 && frame < fade_in_frames) {
            fade *= static_cast<double>(frame) / static_cast<double>(fade_in_frames);
        }
        if (fade_out_frames > 0 && frame + fade_out_frames >= edit_frames) {
            fade *= static_cast<double>(edit_frames - 1 - frame) / static_cast<double>(fade_out_frames);
        }
        for (std::size_t channel = 0; channel < channels; ++channel) {
            double value = static_cast<double>(
                               source.samples[(start_frame + frame) * channels + channel]) /
                           32768.0;
            value = std::clamp(value * scale * fade, -1.0, 1.0);
            out->samples[frame * channels + channel] =
                static_cast<std::int16_t>(std::llround(value * 32767.0));
        }
    }
    return true;
}

}  // namespace core
}  // namespace cec

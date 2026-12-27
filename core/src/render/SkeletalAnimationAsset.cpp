#include "render/SkeletalAnimationAsset.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "render/Rasterizer.h"

namespace cec {
namespace core {

namespace detail_animation_file {

constexpr unsigned char kMagic[4] = {'P', 'D', 'A', 'N'};
constexpr unsigned int kVersion = 1;
constexpr unsigned int kMaxJoints = 4096;
constexpr unsigned int kMaxClips = 4096;
constexpr unsigned int kMaxTimes = 200000;
constexpr size_t kMaxStringBytes = 4096;

void setError(std::string* error, const std::string& message) {
    if (error) *error = message;
}

bool writeBytes(FILE* file, const void* data, size_t bytes) {
    if (bytes == 0) return true;
    return std::fwrite(data, 1, bytes, file) == bytes;
}

bool readBytes(FILE* file, void* data, size_t bytes) {
    if (bytes == 0) return true;
    return std::fread(data, 1, bytes, file) == bytes;
}

bool writeU32(FILE* file, std::uint32_t value) {
    unsigned char bytes[4] = {static_cast<unsigned char>(value & 0xFFu),
                              static_cast<unsigned char>((value >> 8) & 0xFFu),
                              static_cast<unsigned char>((value >> 16) & 0xFFu),
                              static_cast<unsigned char>((value >> 24) & 0xFFu)};
    return writeBytes(file, bytes, sizeof(bytes));
}

bool readU32(FILE* file, std::uint32_t* value) {
    unsigned char bytes[4] = {};
    if (!value || !readBytes(file, bytes, sizeof(bytes))) return false;
    *value = static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8) |
             (static_cast<std::uint32_t>(bytes[2]) << 16) | (static_cast<std::uint32_t>(bytes[3]) << 24);
    return true;
}

bool writeFloat(FILE* file, float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return writeU32(file, bits);
}

bool readFloat(FILE* file, float* value) {
    std::uint32_t bits = 0;
    if (!value || !readU32(file, &bits)) return false;
    std::memcpy(value, &bits, sizeof(bits));
    return true;
}

bool writeString(FILE* file, const std::string& text) {
    return text.size() <= kMaxStringBytes && writeU32(file, static_cast<std::uint32_t>(text.size())) &&
           writeBytes(file, text.data(), text.size());
}

bool readString(FILE* file, std::string* out) {
    std::uint32_t size = 0;
    if (!out || !readU32(file, &size) || size > kMaxStringBytes) return false;
    out->assign(size, '\0');
    return readBytes(file, out->empty() ? nullptr : &(*out)[0], size);
}

bool finiteTransform(const BoneTransform& pose) {
    const float values[] = {pose.translation.x, pose.translation.y, pose.translation.z,
                            pose.rotation.w,    pose.rotation.x,    pose.rotation.y,
                            pose.rotation.z,    pose.scale.x,       pose.scale.y,
                            pose.scale.z};
    for (float value : values) {
        if (!std::isfinite(value)) return false;
    }
    return true;
}

bool readHeader(FILE* file, const std::string& path, SkeletalAnimationAssetHeader* out, std::string* error) {
    unsigned char magic[4] = {};
    std::uint32_t version = 0;
    if (!readBytes(file, magic, sizeof(magic)) || std::memcmp(magic, kMagic, sizeof(kMagic)) != 0) {
        setError(error, "invalid animation asset magic: " + path);
        return false;
    }
    if (!readU32(file, &version) || version != kVersion) {
        setError(error, "unsupported animation asset version: " + path);
        return false;
    }
    SkeletalAnimationAssetHeader header;
    if (!readU32(file, &header.joint_count) || header.joint_count == 0 || header.joint_count > kMaxJoints) {
        setError(error, "invalid animation joint count: " + path);
        return false;
    }
    for (std::uint32_t i = 0; i < header.joint_count; ++i) {
        std::string name;
        if (!readString(file, &name)) {
            setError(error, "truncated animation joint names: " + path);
            return false;
        }
    }
    if (!readU32(file, &header.clip_count) || header.clip_count == 0 || header.clip_count > kMaxClips) {
        setError(error, "invalid animation clip count: " + path);
        return false;
    }
    for (std::uint32_t i = 0; i < header.clip_count; ++i) {
        std::string name;
        float duration = 0.0f;
        std::uint32_t times = 0;
        std::uint32_t joints = 0;
        if (!readString(file, &name) || !readFloat(file, &duration) || !readU32(file, &times) ||
            !readU32(file, &joints)) {
            setError(error, "truncated animation clip header: " + path);
            return false;
        }
        if (!std::isfinite(duration) || duration < 0.0f || times == 0 || times > kMaxTimes ||
            joints != header.joint_count) {
            setError(error, "invalid animation clip header: " + path);
            return false;
        }
        const std::uint64_t pose_bytes =
            static_cast<std::uint64_t>(times) * joints * sizeof(BoneTransform) + static_cast<std::uint64_t>(times) * 4u;
        if (pose_bytes > 0x40000000ull) {
            setError(error, "animation clip exceeds buffer limits: " + path);
            return false;
        }
        if (std::fseek(file, static_cast<long>(pose_bytes), SEEK_CUR) != 0) {
            setError(error, "truncated animation clip data: " + path);
            return false;
        }
        header.total_duration = std::max(header.total_duration, duration);
    }
    if (out) *out = header;
    return true;
}

}  // namespace detail_animation_file
using namespace detail_animation_file;

const char* skeletalAnimationAssetExtension() { return ".pdanim"; }

bool makeSkeletalAnimationAsset(SkeletalAnimationAsset input,
                                std::shared_ptr<const SkeletalAnimationAsset>* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid animation asset output");
        return false;
    }
    if (input.joint_names.empty() || input.joint_names.size() > kMaxJoints || input.clips.empty() ||
        input.clips.size() > kMaxClips) {
        setError(error, "Empty animation, skeleton or resource budget exceeded");
        return false;
    }
    for (const std::string& name : input.joint_names) {
        if (name.size() > kMaxStringBytes) {
            setError(error, "Animation joint name is too long");
            return false;
        }
    }
    input.content_id = 1469598103934665603ull;
    auto add = [&](const void* src, size_t bytes) {
        const auto* data = static_cast<const unsigned char*>(src);
        for (size_t i = 0; i < bytes; ++i) input.content_id = (input.content_id ^ data[i]) * 1099511628211ull;
    };
    for (const std::string& name : input.joint_names) add(name.data(), name.size());
    for (SkeletalAnimationClip& clip : input.clips) {
        if (clip.name.size() > kMaxStringBytes || clip.times.empty() || clip.times.size() > kMaxTimes ||
            clip.poses.size() != clip.times.size() * input.joint_names.size()) {
            setError(error, "Invalid animation clip dimensions");
            return false;
        }
        for (size_t i = 0; i < clip.times.size(); ++i) {
            const float time = clip.times[i];
            if (!std::isfinite(time) || time < 0.0f || (i > 0 && time < clip.times[i - 1])) {
                setError(error, "Invalid animation key time sequence");
                return false;
            }
        }
        clip.duration = static_cast<float>(clip.times.back());
        for (BoneTransform& pose : clip.poses) {
            if (!finiteTransform(pose)) {
                setError(error, "Non-finite animation transform");
                return false;
            }
            pose.rotation = normalizeQuat(pose.rotation);
        }
        add(clip.name.data(), clip.name.size());
        add(clip.times.data(), clip.times.size() * sizeof(float));
        add(clip.poses.data(), clip.poses.size() * sizeof(BoneTransform));
    }
    input.version = nextRenderId();
    auto asset = std::make_shared<const SkeletalAnimationAsset>(std::move(input));
    *out = asset;
    return true;
}

bool saveSkeletalAnimationAsset(const std::string& path, const SkeletalAnimationAsset& data, std::string* error) {
    if (error) error->clear();
    if (path.empty() || data.joint_names.empty() || data.joint_names.size() > kMaxJoints || data.clips.empty() ||
        data.clips.size() > kMaxClips) {
        setError(error, "Invalid animation data or path");
        return false;
    }
    FILE* file = nullptr;
    const std::filesystem::path wide = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide.c_str(), L"wb") != 0 || !file) {
        setError(error, "cannot create animation asset: " + path);
        return false;
    }
    bool ok = writeBytes(file, kMagic, sizeof(kMagic)) && writeU32(file, kVersion) &&
              writeU32(file, static_cast<std::uint32_t>(data.joint_names.size()));
    for (size_t i = 0; ok && i < data.joint_names.size(); ++i) ok = writeString(file, data.joint_names[i]);
    ok = ok && writeU32(file, static_cast<std::uint32_t>(data.clips.size()));
    for (size_t c = 0; ok && c < data.clips.size(); ++c) {
        const SkeletalAnimationClip& clip = data.clips[c];
        if (clip.times.empty() || clip.times.size() > kMaxTimes ||
            clip.poses.size() != clip.times.size() * data.joint_names.size()) {
            ok = false;
            break;
        }
        ok = writeString(file, clip.name) && writeFloat(file, clip.duration) &&
             writeU32(file, static_cast<std::uint32_t>(clip.times.size())) &&
             writeU32(file, static_cast<std::uint32_t>(data.joint_names.size()));
        for (size_t i = 0; ok && i < clip.times.size(); ++i) ok = writeFloat(file, clip.times[i]);
        for (size_t i = 0; ok && i < clip.poses.size(); ++i) {
            const BoneTransform& pose = clip.poses[i];
            ok = writeFloat(file, pose.translation.x) && writeFloat(file, pose.translation.y) &&
                 writeFloat(file, pose.translation.z) && writeFloat(file, pose.rotation.w) &&
                 writeFloat(file, pose.rotation.x) && writeFloat(file, pose.rotation.y) &&
                 writeFloat(file, pose.rotation.z) && writeFloat(file, pose.scale.x) &&
                 writeFloat(file, pose.scale.y) && writeFloat(file, pose.scale.z);
        }
    }
    if (file) std::fclose(file);
    if (!ok) {
        setError(error, "failed to write animation asset: " + path);
        return false;
    }
    return true;
}

bool loadSkeletalAnimationAsset(const std::string& path, SkeletalAnimationAsset* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid animation asset output");
        return false;
    }
    FILE* file = nullptr;
    const std::filesystem::path wide = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide.c_str(), L"rb") != 0 || !file) {
        setError(error, "cannot open animation asset: " + path);
        return false;
    }
    unsigned char magic[4] = {};
    std::uint32_t version = 0;
    SkeletalAnimationAsset result;
    bool ok = readBytes(file, magic, sizeof(magic)) && std::memcmp(magic, kMagic, sizeof(kMagic)) == 0 &&
              readU32(file, &version) && version == kVersion;
    std::uint32_t joint_count = 0;
    ok = ok && readU32(file, &joint_count) && joint_count > 0 && joint_count <= kMaxJoints;
    if (ok) result.joint_names.resize(joint_count);
    for (std::uint32_t i = 0; ok && i < joint_count; ++i) ok = readString(file, &result.joint_names[i]);
    std::uint32_t clip_count = 0;
    ok = ok && readU32(file, &clip_count) && clip_count > 0 && clip_count <= kMaxClips;
    for (std::uint32_t c = 0; ok && c < clip_count; ++c) {
        SkeletalAnimationClip clip;
        std::uint32_t times = 0;
        std::uint32_t joints = 0;
        ok = readString(file, &clip.name) && readFloat(file, &clip.duration) && readU32(file, &times) &&
             readU32(file, &joints) && times > 0 && times <= kMaxTimes && joints == joint_count;
        if (!ok) break;
        clip.times.resize(times);
        clip.poses.resize(static_cast<size_t>(times) * joints);
        for (std::uint32_t i = 0; ok && i < times; ++i) ok = readFloat(file, &clip.times[i]);
        for (size_t i = 0; ok && i < clip.poses.size(); ++i) {
            BoneTransform& pose = clip.poses[i];
            ok = readFloat(file, &pose.translation.x) && readFloat(file, &pose.translation.y) &&
                 readFloat(file, &pose.translation.z) && readFloat(file, &pose.rotation.w) &&
                 readFloat(file, &pose.rotation.x) && readFloat(file, &pose.rotation.y) &&
                 readFloat(file, &pose.rotation.z) && readFloat(file, &pose.scale.x) &&
                 readFloat(file, &pose.scale.y) && readFloat(file, &pose.scale.z);
        }
        if (ok) result.clips.push_back(std::move(clip));
    }
    if (ok && std::fgetc(file) != EOF) ok = false;
    if (file) std::fclose(file);
    if (!ok) {
        setError(error, "truncated or corrupt animation asset: " + path);
        return false;
    }
    *out = std::move(result);
    return true;
}

bool readSkeletalAnimationAssetHeader(const std::string& path, SkeletalAnimationAssetHeader* out,
                                      std::string* error) {
    if (error) error->clear();
    if (!out) {
        setError(error, "invalid animation asset header output");
        return false;
    }
    FILE* file = nullptr;
    const std::filesystem::path wide = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide.c_str(), L"rb") != 0 || !file) {
        setError(error, "cannot open animation asset: " + path);
        return false;
    }
    const bool ok = readHeader(file, path, out, error);
    if (file) std::fclose(file);
    return ok;
}

void sampleSkeletalAnimation(const SkeletalAnimationAsset& asset, int clip_index, float time,
                             std::vector<BoneTransform>* out) {
    if (!out) return;
    out->clear();
    if (clip_index < 0 || clip_index >= static_cast<int>(asset.clips.size()) || asset.joint_names.empty()) return;
    const SkeletalAnimationClip& clip = asset.clips[static_cast<size_t>(clip_index)];
    const size_t joints = asset.joint_names.size();
    if (clip.times.empty() || clip.poses.size() != clip.times.size() * joints) return;
    out->assign(joints, BoneTransform());
    if (time <= clip.times.front()) {
        std::copy_n(clip.poses.begin(), joints, out->begin());
        return;
    }
    if (time >= clip.times.back()) {
        std::copy_n(clip.poses.end() - static_cast<std::ptrdiff_t>(joints), joints, out->begin());
        return;
    }
    const auto upper = std::upper_bound(clip.times.begin(), clip.times.end(), time);
    const size_t next = static_cast<size_t>(upper - clip.times.begin());
    const size_t prev = next > 0 ? next - 1 : 0;
    const float t0 = clip.times[prev];
    const float t1 = clip.times[next];
    const float blend = t1 > t0 ? clampf((time - t0) / (t1 - t0), 0.0f, 1.0f) : 0.0f;
    for (size_t j = 0; j < joints; ++j) {
        const BoneTransform& a = clip.poses[prev * joints + j];
        const BoneTransform& b = clip.poses[next * joints + j];
        BoneTransform result;
        result.translation = lerp(a.translation, b.translation, blend);
        result.scale = lerp(a.scale, b.scale, blend);
        Quat qa = normalizeQuat(a.rotation);
        Quat qb = normalizeQuat(b.rotation);
        float cosine = qa.w * qb.w + qa.x * qb.x + qa.y * qb.y + qa.z * qb.z;
        if (cosine < 0.0f) {
            qb = Quat(-qb.w, -qb.x, -qb.y, -qb.z);
            cosine = -cosine;
        }
        if (cosine > 0.9995f) {
            result.rotation = normalizeQuat(Quat(qa.w + (qb.w - qa.w) * blend, qa.x + (qb.x - qa.x) * blend,
                                                 qa.y + (qb.y - qa.y) * blend, qa.z + (qb.z - qa.z) * blend));
        } else {
            const float angle = std::acos(std::min(1.0f, cosine));
            const float sine = std::sin(angle);
            const float wa = std::sin((1.0f - blend) * angle) / sine;
            const float wb = std::sin(blend * angle) / sine;
            result.rotation = normalizeQuat(Quat(qa.w * wa + qb.w * wb, qa.x * wa + qb.x * wb,
                                                 qa.y * wa + qb.y * wb, qa.z * wa + qb.z * wb));
        }
        (*out)[j] = result;
    }
}

}  // namespace core
}  // namespace cec

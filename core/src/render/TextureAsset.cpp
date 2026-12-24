#include "render/TextureAsset.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace cec {
namespace core {

namespace detail_texture_asset {

constexpr char kMagic[4] = {'P', 'D', 'T', 'X'};
constexpr unsigned int kVersion = 1;
constexpr size_t kHeaderSize = 24;
constexpr int kMaxDimension = 8192;
constexpr unsigned int kFlagNormal = 1u << 0;
constexpr unsigned int kFlagRoughness = 1u << 1;

std::atomic<unsigned long long> g_texture_revision{1};

void setError(std::string* error, const std::string& message) {
    if (error) *error = message;
}

std::string lowerAscii(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string normalizeReferencePath(const std::string& path) {
    std::string out = path;
    for (char& c : out) {
        if (c == '\\') c = '/';
    }
    while (out.rfind("./", 0) == 0) out.erase(0, 2);
    return out;
}

bool validLayerSizes(const TextureAssetData& data) {
    if (data.width <= 0 || data.height <= 0) return false;
    if (data.width > kMaxDimension || data.height > kMaxDimension) return false;
    const size_t pixel_bytes = static_cast<size_t>(data.width) * static_cast<size_t>(data.height) * 4u;
    if (data.pixels.size() != pixel_bytes) return false;
    if (!data.normal_pixels.empty() && data.normal_pixels.size() != pixel_bytes) return false;
    if (!data.roughness_pixels.empty() && data.roughness_pixels.size() != pixel_bytes) return false;
    return true;
}

void writeU32(unsigned int value, unsigned char* out) {
    out[0] = static_cast<unsigned char>(value & 0xFFu);
    out[1] = static_cast<unsigned char>((value >> 8) & 0xFFu);
    out[2] = static_cast<unsigned char>((value >> 16) & 0xFFu);
    out[3] = static_cast<unsigned char>((value >> 24) & 0xFFu);
}

unsigned int readU32(const unsigned char* in) {
    return static_cast<unsigned int>(in[0]) | (static_cast<unsigned int>(in[1]) << 8) |
           (static_cast<unsigned int>(in[2]) << 16) | (static_cast<unsigned int>(in[3]) << 24);
}

bool readHeaderFile(const std::string& path, unsigned char* header, std::string* error) {
    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "rb") != 0 || !file) {
        setError(error, "cannot open texture asset: " + path);
        return false;
    }
    const size_t got = std::fread(header, 1, kHeaderSize, file);
    std::fclose(file);
    if (got != kHeaderSize) {
        setError(error, "truncated texture asset header: " + path);
        return false;
    }
    return true;
}

bool parseHeader(const unsigned char* header, const std::string& path, TextureAssetHeader* out, std::string* error) {
    if (std::memcmp(header, kMagic, 4) != 0) {
        setError(error, "invalid texture asset magic: " + path);
        return false;
    }
    const unsigned int version = readU32(header + 4);
    if (version != kVersion) {
        setError(error, "unsupported texture asset version: " + path);
        return false;
    }
    const int width = static_cast<int>(readU32(header + 8));
    const int height = static_cast<int>(readU32(header + 12));
    if (width <= 0 || height <= 0 || width > kMaxDimension || height > kMaxDimension) {
        setError(error, "invalid texture asset size: " + path);
        return false;
    }
    const unsigned int flags = readU32(header + 16);
    if (out) {
        out->width = width;
        out->height = height;
        out->has_normal = (flags & kFlagNormal) != 0;
        out->has_roughness = (flags & kFlagRoughness) != 0;
    }
    return true;
}

float luminanceAt(const unsigned char* rgba, int width, int height, int x, int y) {
    const int cx = std::clamp(x, 0, width - 1);
    const int cy = std::clamp(y, 0, height - 1);
    const unsigned char* pixel = rgba + (static_cast<size_t>(cy) * static_cast<size_t>(width) + static_cast<size_t>(cx)) * 4u;
    return (0.299f * static_cast<float>(pixel[0]) + 0.587f * static_cast<float>(pixel[1]) +
            0.114f * static_cast<float>(pixel[2])) /
           255.0f;
}

unsigned char toByte(float value) {
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    return static_cast<unsigned char>(std::lround(clamped * 255.0f));
}

}  // namespace detail_texture_asset
using namespace detail_texture_asset;

const char* textureAssetExtension() { return ".pdtexture"; }

unsigned long long textureAssetRevision() { return g_texture_revision.load(); }

void invalidateTextureAssets() { g_texture_revision.fetch_add(1); }

bool decodeImageFile(const std::string& path, std::vector<unsigned char>* out_rgba, int* out_width, int* out_height,
                     std::string* error) {
    if (!out_rgba || !out_width || !out_height) {
        setError(error, "invalid decode output");
        return false;
    }
    struct Scope {
        bool owns = false;
        ~Scope() {
            if (owns) CoUninitialize();
        }
    } scope;
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    scope.owns = SUCCEEDED(init);

    Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
        setError(error, "WIC imaging factory unavailable");
        return false;
    }
    std::error_code ec;
    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    if (!std::filesystem::is_regular_file(wide_path, ec)) {
        setError(error, "image file not found: " + path);
        return false;
    }
    if (FAILED(factory->CreateDecoderFromFilename(wide_path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad,
                                                  &decoder))) {
        setError(error, "unsupported image format: " + path);
        return false;
    }
    UINT width = 0;
    UINT height = 0;
    if (FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) || width == 0 || height == 0 ||
        width > static_cast<UINT>(kMaxDimension) || height > static_cast<UINT>(kMaxDimension)) {
        setError(error, "invalid or oversized image: " + path);
        return false;
    }
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0,
                                     WICBitmapPaletteTypeCustom))) {
        setError(error, "failed to convert image pixels: " + path);
        return false;
    }
    out_rgba->resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    if (FAILED(converter->CopyPixels(nullptr, width * 4u, static_cast<UINT>(out_rgba->size()), out_rgba->data()))) {
        out_rgba->clear();
        setError(error, "failed to read image pixels: " + path);
        return false;
    }
    *out_width = static_cast<int>(width);
    *out_height = static_cast<int>(height);
    return true;
}

bool saveTextureAsset(const std::string& path, const TextureAssetData& data, std::string* error) {
    if (!validLayerSizes(data)) {
        setError(error, "invalid texture asset data");
        return false;
    }
    unsigned char header[kHeaderSize] = {};
    std::memcpy(header, kMagic, 4);
    writeU32(kVersion, header + 4);
    writeU32(static_cast<unsigned int>(data.width), header + 8);
    writeU32(static_cast<unsigned int>(data.height), header + 12);
    unsigned int flags = 0;
    if (!data.normal_pixels.empty()) flags |= kFlagNormal;
    if (!data.roughness_pixels.empty()) flags |= kFlagRoughness;
    writeU32(flags, header + 16);
    writeU32(0, header + 20);

    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    std::error_code ec;
    if (!wide_path.parent_path().empty()) std::filesystem::create_directories(wide_path.parent_path(), ec);
    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "wb") != 0 || !file) {
        setError(error, "cannot write texture asset: " + path);
        return false;
    }
    bool ok = std::fwrite(header, 1, kHeaderSize, file) == kHeaderSize;
    if (ok) ok = std::fwrite(data.pixels.data(), 1, data.pixels.size(), file) == data.pixels.size();
    if (ok && !data.normal_pixels.empty()) {
        ok = std::fwrite(data.normal_pixels.data(), 1, data.normal_pixels.size(), file) == data.normal_pixels.size();
    }
    if (ok && !data.roughness_pixels.empty()) {
        ok = std::fwrite(data.roughness_pixels.data(), 1, data.roughness_pixels.size(), file) ==
             data.roughness_pixels.size();
    }
    if (std::fclose(file) != 0) ok = false;
    if (!ok) {
        setError(error, "failed to write texture asset: " + path);
        return false;
    }
    invalidateTextureAssets();
    return true;
}

bool readTextureAssetHeader(const std::string& path, TextureAssetHeader* out, std::string* error) {
    unsigned char header[kHeaderSize] = {};
    if (!readHeaderFile(path, header, error)) return false;
    return parseHeader(header, path, out, error);
}

bool loadTextureAsset(const std::string& path, TextureAssetData* out, std::string* error) {
    if (!out) {
        setError(error, "invalid texture asset output");
        return false;
    }
    TextureAssetHeader header;
    if (!readTextureAssetHeader(path, &header, error)) return false;
    const size_t pixel_bytes = static_cast<size_t>(header.width) * static_cast<size_t>(header.height) * 4u;
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in.is_open()) {
        setError(error, "cannot open texture asset: " + path);
        return false;
    }
    in.seekg(static_cast<std::streamoff>(kHeaderSize), std::ios::beg);
    TextureAssetData data;
    data.width = header.width;
    data.height = header.height;
    data.pixels.resize(pixel_bytes);
    in.read(reinterpret_cast<char*>(data.pixels.data()), static_cast<std::streamsize>(pixel_bytes));
    if (!in || static_cast<size_t>(in.gcount()) != pixel_bytes) {
        setError(error, "truncated texture asset pixels: " + path);
        return false;
    }
    if (header.has_normal) {
        data.normal_pixels.resize(pixel_bytes);
        in.read(reinterpret_cast<char*>(data.normal_pixels.data()), static_cast<std::streamsize>(pixel_bytes));
        if (!in || static_cast<size_t>(in.gcount()) != pixel_bytes) {
            setError(error, "truncated texture normal layer: " + path);
            return false;
        }
    }
    if (header.has_roughness) {
        data.roughness_pixels.resize(pixel_bytes);
        in.read(reinterpret_cast<char*>(data.roughness_pixels.data()), static_cast<std::streamsize>(pixel_bytes));
        if (!in || static_cast<size_t>(in.gcount()) != pixel_bytes) {
            setError(error, "truncated texture roughness layer: " + path);
            return false;
        }
    }
    *out = std::move(data);
    return true;
}

bool loadTextureLayer(const std::string& path, int layer, std::vector<unsigned char>* out_rgba, int* out_width,
                      int* out_height, std::string* error) {
    if (!out_rgba || !out_width || !out_height) {
        setError(error, "invalid layer output");
        return false;
    }
    TextureAssetHeader header;
    if (!readTextureAssetHeader(path, &header, error)) return false;
    if (layer < kTextureLayerColor || layer > kTextureLayerRoughness) layer = kTextureLayerColor;
    if (layer == kTextureLayerNormal && !header.has_normal) {
        setError(error, "texture normal layer unavailable: " + path);
        return false;
    }
    if (layer == kTextureLayerRoughness && !header.has_roughness) {
        setError(error, "texture roughness layer unavailable: " + path);
        return false;
    }
    const size_t pixel_bytes = static_cast<size_t>(header.width) * static_cast<size_t>(header.height) * 4u;
    size_t offset = kHeaderSize;
    if (layer == kTextureLayerNormal) offset = kHeaderSize + pixel_bytes;
    else if (layer == kTextureLayerRoughness) {
        offset = kHeaderSize + pixel_bytes + (header.has_normal ? pixel_bytes : 0u);
    }
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in.is_open()) {
        setError(error, "cannot open texture asset: " + path);
        return false;
    }
    in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    out_rgba->resize(pixel_bytes);
    in.read(reinterpret_cast<char*>(out_rgba->data()), static_cast<std::streamsize>(pixel_bytes));
    if (!in || static_cast<size_t>(in.gcount()) != pixel_bytes) {
        out_rgba->clear();
        setError(error, "truncated texture asset layer: " + path);
        return false;
    }
    *out_width = header.width;
    *out_height = header.height;
    return true;
}

void generateNormalMapPixels(const unsigned char* rgba, int width, int height, float strength,
                             std::vector<unsigned char>* out_rgba) {
    if (!out_rgba) return;
    out_rgba->clear();
    if (!rgba || width <= 0 || height <= 0) return;
    if (width > kMaxDimension || height > kMaxDimension) return;
    out_rgba->resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    const float scale = std::clamp(strength, 0.05f, 16.0f);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const float tl = luminanceAt(rgba, width, height, x - 1, y - 1);
            const float t = luminanceAt(rgba, width, height, x, y - 1);
            const float tr = luminanceAt(rgba, width, height, x + 1, y - 1);
            const float l = luminanceAt(rgba, width, height, x - 1, y);
            const float r = luminanceAt(rgba, width, height, x + 1, y);
            const float bl = luminanceAt(rgba, width, height, x - 1, y + 1);
            const float b = luminanceAt(rgba, width, height, x, y + 1);
            const float br = luminanceAt(rgba, width, height, x + 1, y + 1);
            const float dx = (tr + 2.0f * r + br) - (tl + 2.0f * l + bl);
            const float dy = (bl + 2.0f * b + br) - (tl + 2.0f * t + tr);
            float nx = -dx * scale;
            float ny = -dy * scale;
            float nz = 1.0f;
            const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (len > 1e-6f) {
                nx /= len;
                ny /= len;
                nz /= len;
            }
            unsigned char* out = out_rgba->data() +
                                 (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4u;
            out[0] = toByte(nx * 0.5f + 0.5f);
            out[1] = toByte(ny * 0.5f + 0.5f);
            out[2] = toByte(nz * 0.5f + 0.5f);
            out[3] = 255;
        }
    }
}

void generateRoughnessMapPixels(const unsigned char* rgba, int width, int height, std::vector<unsigned char>* out_rgba) {
    if (!out_rgba) return;
    out_rgba->clear();
    if (!rgba || width <= 0 || height <= 0) return;
    if (width > kMaxDimension || height > kMaxDimension) return;
    out_rgba->resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const float center = luminanceAt(rgba, width, height, x, y);
            const float neighbor = 0.25f * (luminanceAt(rgba, width, height, x - 1, y) +
                                            luminanceAt(rgba, width, height, x + 1, y) +
                                            luminanceAt(rgba, width, height, x, y - 1) +
                                            luminanceAt(rgba, width, height, x, y + 1));
            const float contrast = std::fabs(center - neighbor);
            const unsigned char* pixel =
                rgba + (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4u;
            const float max_channel = std::max({pixel[0], pixel[1], pixel[2]}) / 255.0f;
            const float min_channel = std::min({pixel[0], pixel[1], pixel[2]}) / 255.0f;
            const float saturation = max_channel > 1e-4f ? (max_channel - min_channel) / max_channel : 0.0f;
            float roughness = 0.65f - (center - 0.5f) * 0.55f + contrast * 1.35f + saturation * 0.18f;
            roughness = std::clamp(roughness, 0.05f, 1.0f);
            const unsigned char byte = toByte(roughness);
            unsigned char* out = out_rgba->data() +
                                 (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4u;
            out[0] = byte;
            out[1] = byte;
            out[2] = byte;
            out[3] = 255;
        }
    }
}

void splitTextureReference(const std::string& reference, std::string* out_path, int* out_layer) {
    std::string path = reference;
    int layer = kTextureLayerColor;
    const size_t hash = reference.rfind('#');
    if (hash != std::string::npos) {
        path = reference.substr(0, hash);
        const std::string suffix = lowerAscii(reference.substr(hash + 1));
        if (suffix == "normal") layer = kTextureLayerNormal;
        else if (suffix == "roughness") layer = kTextureLayerRoughness;
    }
    if (out_path) *out_path = path;
    if (out_layer) *out_layer = layer;
}

bool isTextureAssetReference(const std::string& reference) {
    std::string path;
    splitTextureReference(reference, &path, nullptr);
    if (path.empty()) return false;
    const std::string ext = lowerAscii(std::filesystem::u8path(path).extension().u8string());
    return ext == textureAssetExtension();
}

bool replaceTextureReference(const std::string& reference, const std::string& old_path, const std::string& new_path,
                             std::string* out_reference) {
    if (reference.empty() || old_path.empty()) return false;
    std::string path;
    int layer = kTextureLayerColor;
    splitTextureReference(reference, &path, &layer);
    if (normalizeReferencePath(path) != normalizeReferencePath(old_path)) return false;
    if (!out_reference) return true;
    std::string replaced = new_path;
    if (reference.find('#') != std::string::npos) {
        if (layer == kTextureLayerNormal) replaced += "#normal";
        else if (layer == kTextureLayerRoughness) replaced += "#roughness";
    }
    *out_reference = replaced;
    return true;
}

}  // namespace core
}  // namespace cec

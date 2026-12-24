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
constexpr unsigned int kVersion1 = 1;
constexpr unsigned int kVersion2 = 2;
constexpr size_t kHeaderSizeV1 = 24;
constexpr size_t kHeaderSizeV2 = 32;
constexpr int kMaxDimension = 8192;
constexpr unsigned int kFlagNormal = 1u << 0;
constexpr unsigned int kFlagRoughness = 1u << 1;
constexpr unsigned int kFlagSource = 1u << 2;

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

bool validDims(int width, int height) {
    return width > 0 && height > 0 && width <= kMaxDimension && height <= kMaxDimension;
}

size_t layerBytes(int width, int height) {
    return static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
}

bool validLayerSizes(const TextureAssetData& data) {
    if (!validDims(data.width, data.height)) return false;
    const size_t bytes = layerBytes(data.width, data.height);
    if (data.pixels.size() != bytes) return false;
    if (!data.normal_pixels.empty() && data.normal_pixels.size() != bytes) return false;
    if (!data.roughness_pixels.empty() && data.roughness_pixels.size() != bytes) return false;
    return true;
}

bool validSourceLayer(const TextureAssetData& data) {
    if (!validDims(data.source_width, data.source_height)) return false;
    return data.source_pixels.size() == layerBytes(data.source_width, data.source_height);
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

bool readRawHeader(const std::string& path, unsigned char* header, size_t* out_size, std::string* error) {
    FILE* file = nullptr;
    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    if (_wfopen_s(&file, wide_path.c_str(), L"rb") != 0 || !file) {
        setError(error, "cannot open texture asset: " + path);
        return false;
    }
    unsigned char prefix[16] = {};
    if (std::fread(prefix, 1, sizeof(prefix), file) != sizeof(prefix)) {
        std::fclose(file);
        setError(error, "truncated texture asset header: " + path);
        return false;
    }
    if (std::memcmp(prefix, kMagic, 4) != 0) {
        std::fclose(file);
        setError(error, "invalid texture asset magic: " + path);
        return false;
    }
    const unsigned int version = readU32(prefix + 4);
    size_t header_size = 0;
    if (version == kVersion1) header_size = kHeaderSizeV1;
    else if (version == kVersion2) header_size = kHeaderSizeV2;
    else {
        std::fclose(file);
        setError(error, "unsupported texture asset version: " + path);
        return false;
    }
    std::rewind(file);
    if (std::fread(header, 1, header_size, file) != header_size) {
        std::fclose(file);
        setError(error, "truncated texture asset header: " + path);
        return false;
    }
    std::fclose(file);
    if (out_size) *out_size = header_size;
    return true;
}

bool parseHeader(const unsigned char* header, size_t header_size, const std::string& path, TextureAssetHeader* out,
                 std::string* error) {
    if (std::memcmp(header, kMagic, 4) != 0) {
        setError(error, "invalid texture asset magic: " + path);
        return false;
    }
    const unsigned int version = readU32(header + 4);
    if ((version == kVersion1 && header_size != kHeaderSizeV1) ||
        (version == kVersion2 && header_size != kHeaderSizeV2) ||
        (version != kVersion1 && version != kVersion2)) {
        setError(error, "unsupported texture asset version: " + path);
        return false;
    }
    const int width = static_cast<int>(readU32(header + 8));
    const int height = static_cast<int>(readU32(header + 12));
    if (!validDims(width, height)) {
        setError(error, "invalid texture asset size: " + path);
        return false;
    }
    const unsigned int flags = readU32(header + 16);
    int source_width = width;
    int source_height = height;
    bool has_source = false;
    if (version == kVersion2) {
        has_source = (flags & kFlagSource) != 0;
        if (has_source) {
            source_width = static_cast<int>(readU32(header + 24));
            source_height = static_cast<int>(readU32(header + 28));
            if (!validDims(source_width, source_height)) {
                setError(error, "invalid texture asset source size: " + path);
                return false;
            }
        }
    }
    if (out) {
        out->width = width;
        out->height = height;
        out->has_normal = (flags & kFlagNormal) != 0;
        out->has_roughness = (flags & kFlagRoughness) != 0;
        out->has_source = has_source;
        out->source_width = source_width;
        out->source_height = source_height;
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

void resampleDerivedLayer(std::vector<unsigned char>* layer, int old_width, int old_height, int new_width,
                          int new_height) {
    if (!layer || layer->empty()) return;
    if (old_width <= 0 || old_height <= 0) return;
    if (layer->size() != layerBytes(old_width, old_height)) return;
    std::vector<unsigned char> resampled;
    resampleTextureRgba(*layer, old_width, old_height, new_width, new_height, &resampled);
    if (!resampled.empty()) layer->swap(resampled);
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
    const bool use_own_source = validSourceLayer(data);
    const unsigned char* source_data = use_own_source ? data.source_pixels.data() : data.pixels.data();
    const int source_width = use_own_source ? data.source_width : data.width;
    const int source_height = use_own_source ? data.source_height : data.height;

    unsigned char header[kHeaderSizeV2] = {};
    std::memcpy(header, kMagic, 4);
    writeU32(kVersion2, header + 4);
    writeU32(static_cast<unsigned int>(data.width), header + 8);
    writeU32(static_cast<unsigned int>(data.height), header + 12);
    unsigned int flags = kFlagSource;
    if (!data.normal_pixels.empty()) flags |= kFlagNormal;
    if (!data.roughness_pixels.empty()) flags |= kFlagRoughness;
    writeU32(flags, header + 16);
    writeU32(0, header + 20);
    writeU32(static_cast<unsigned int>(source_width), header + 24);
    writeU32(static_cast<unsigned int>(source_height), header + 28);

    const std::filesystem::path wide_path = std::filesystem::u8path(path);
    std::error_code ec;
    if (!wide_path.parent_path().empty()) std::filesystem::create_directories(wide_path.parent_path(), ec);
    FILE* file = nullptr;
    if (_wfopen_s(&file, wide_path.c_str(), L"wb") != 0 || !file) {
        setError(error, "cannot write texture asset: " + path);
        return false;
    }
    bool ok = std::fwrite(header, 1, kHeaderSizeV2, file) == kHeaderSizeV2;
    if (ok) ok = std::fwrite(data.pixels.data(), 1, data.pixels.size(), file) == data.pixels.size();
    if (ok && !data.normal_pixels.empty()) {
        ok = std::fwrite(data.normal_pixels.data(), 1, data.normal_pixels.size(), file) == data.normal_pixels.size();
    }
    if (ok && !data.roughness_pixels.empty()) {
        ok = std::fwrite(data.roughness_pixels.data(), 1, data.roughness_pixels.size(), file) ==
             data.roughness_pixels.size();
    }
    if (ok) {
        const size_t source_bytes = layerBytes(source_width, source_height);
        ok = std::fwrite(source_data, 1, source_bytes, file) == source_bytes;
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
    unsigned char header[kHeaderSizeV2] = {};
    size_t header_size = 0;
    if (!readRawHeader(path, header, &header_size, error)) return false;
    return parseHeader(header, header_size, path, out, error);
}

bool loadTextureAsset(const std::string& path, TextureAssetData* out, std::string* error) {
    if (!out) {
        setError(error, "invalid texture asset output");
        return false;
    }
    unsigned char header[kHeaderSizeV2] = {};
    size_t header_size = 0;
    if (!readRawHeader(path, header, &header_size, error)) return false;
    TextureAssetHeader info;
    if (!parseHeader(header, header_size, path, &info, error)) return false;

    const size_t base_bytes = layerBytes(info.width, info.height);
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in.is_open()) {
        setError(error, "cannot open texture asset: " + path);
        return false;
    }
    in.seekg(static_cast<std::streamoff>(header_size), std::ios::beg);
    auto readLayer = [&](size_t bytes, std::vector<unsigned char>* layer, const char* what) -> bool {
        layer->resize(bytes);
        in.read(reinterpret_cast<char*>(layer->data()), static_cast<std::streamsize>(bytes));
        if (!in || static_cast<size_t>(in.gcount()) != bytes) {
            setError(error, std::string("truncated texture ") + what + ": " + path);
            return false;
        }
        return true;
    };

    TextureAssetData data;
    data.width = info.width;
    data.height = info.height;
    if (!readLayer(base_bytes, &data.pixels, "asset pixels")) return false;
    if (info.has_normal && !readLayer(base_bytes, &data.normal_pixels, "normal layer")) return false;
    if (info.has_roughness && !readLayer(base_bytes, &data.roughness_pixels, "roughness layer")) return false;
    if (info.has_source) {
        data.source_width = info.source_width;
        data.source_height = info.source_height;
        if (!readLayer(layerBytes(data.source_width, data.source_height), &data.source_pixels, "source layer")) {
            return false;
        }
    } else {
        data.source_width = info.width;
        data.source_height = info.height;
        data.source_pixels = data.pixels;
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
    unsigned char header[kHeaderSizeV2] = {};
    size_t header_size = 0;
    if (!readRawHeader(path, header, &header_size, error)) return false;
    TextureAssetHeader info;
    if (!parseHeader(header, header_size, path, &info, error)) return false;
    if (layer < kTextureLayerColor || layer > kTextureLayerRoughness) layer = kTextureLayerColor;
    if (layer == kTextureLayerNormal && !info.has_normal) {
        setError(error, "texture normal layer unavailable: " + path);
        return false;
    }
    if (layer == kTextureLayerRoughness && !info.has_roughness) {
        setError(error, "texture roughness layer unavailable: " + path);
        return false;
    }
    const size_t bytes = layerBytes(info.width, info.height);
    size_t offset = header_size;
    if (layer == kTextureLayerNormal) {
        offset = header_size + bytes;
    } else if (layer == kTextureLayerRoughness) {
        offset = header_size + bytes + (info.has_normal ? bytes : 0u);
    }
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in.is_open()) {
        setError(error, "cannot open texture asset: " + path);
        return false;
    }
    in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    out_rgba->resize(bytes);
    in.read(reinterpret_cast<char*>(out_rgba->data()), static_cast<std::streamsize>(bytes));
    if (!in || static_cast<size_t>(in.gcount()) != bytes) {
        out_rgba->clear();
        setError(error, "truncated texture asset layer: " + path);
        return false;
    }
    *out_width = info.width;
    *out_height = info.height;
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

bool textureAssetEnsureSource(TextureAssetData* data) {
    if (!data) return false;
    if (validSourceLayer(*data)) return true;
    if (!validLayerSizes(*data)) return false;
    data->source_width = data->width;
    data->source_height = data->height;
    data->source_pixels = data->pixels;
    return true;
}

void resampleTextureRgba(const std::vector<unsigned char>& src, int src_width, int src_height, int dst_width,
                         int dst_height, std::vector<unsigned char>* out_rgba) {
    if (!out_rgba) return;
    out_rgba->clear();
    if (!validDims(src_width, src_height) || !validDims(dst_width, dst_height)) return;
    if (src.size() < layerBytes(src_width, src_height)) return;
    if (src_width == dst_width && src_height == dst_height) {
        *out_rgba = src;
        return;
    }
    out_rgba->resize(layerBytes(dst_width, dst_height));
    const bool downscale = dst_width < src_width || dst_height < src_height;
    if (downscale) {
        for (int y = 0; y < dst_height; ++y) {
            const int y0 = y * src_height / dst_height;
            const int y1 = std::min(src_height, std::max(y0 + 1, (y + 1) * src_height / dst_height));
            for (int x = 0; x < dst_width; ++x) {
                const int x0 = x * src_width / dst_width;
                const int x1 = std::min(src_width, std::max(x0 + 1, (x + 1) * src_width / dst_width));
                unsigned int sum[4] = {0, 0, 0, 0};
                int count = 0;
                for (int sy = y0; sy < y1; ++sy) {
                    for (int sx = x0; sx < x1; ++sx) {
                        const unsigned char* pixel =
                            src.data() + (static_cast<size_t>(sy) * static_cast<size_t>(src_width) +
                                          static_cast<size_t>(sx)) * 4u;
                        sum[0] += pixel[0];
                        sum[1] += pixel[1];
                        sum[2] += pixel[2];
                        sum[3] += pixel[3];
                        ++count;
                    }
                }
                unsigned char* dst = out_rgba->data() +
                                     (static_cast<size_t>(y) * static_cast<size_t>(dst_width) + static_cast<size_t>(x)) * 4u;
                for (int c = 0; c < 4; ++c) {
                    dst[c] = static_cast<unsigned char>((sum[c] + static_cast<unsigned int>(count / 2)) /
                                                        static_cast<unsigned int>(std::max(1, count)));
                }
            }
        }
        return;
    }
    for (int y = 0; y < dst_height; ++y) {
        const float fy = (static_cast<float>(y) + 0.5f) * static_cast<float>(src_height) /
                             static_cast<float>(dst_height) - 0.5f;
        const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, src_height - 1);
        const int y1 = std::min(y0 + 1, src_height - 1);
        const float ty = std::clamp(fy - static_cast<float>(y0), 0.0f, 1.0f);
        for (int x = 0; x < dst_width; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) * static_cast<float>(src_width) /
                                 static_cast<float>(dst_width) - 0.5f;
            const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, src_width - 1);
            const int x1 = std::min(x0 + 1, src_width - 1);
            const float tx = std::clamp(fx - static_cast<float>(x0), 0.0f, 1.0f);
            const unsigned char* p00 = src.data() +
                                       (static_cast<size_t>(y0) * static_cast<size_t>(src_width) + static_cast<size_t>(x0)) * 4u;
            const unsigned char* p10 = src.data() +
                                       (static_cast<size_t>(y0) * static_cast<size_t>(src_width) + static_cast<size_t>(x1)) * 4u;
            const unsigned char* p01 = src.data() +
                                       (static_cast<size_t>(y1) * static_cast<size_t>(src_width) + static_cast<size_t>(x0)) * 4u;
            const unsigned char* p11 = src.data() +
                                       (static_cast<size_t>(y1) * static_cast<size_t>(src_width) + static_cast<size_t>(x1)) * 4u;
            unsigned char* dst = out_rgba->data() +
                                 (static_cast<size_t>(y) * static_cast<size_t>(dst_width) + static_cast<size_t>(x)) * 4u;
            for (int c = 0; c < 4; ++c) {
                const float top = static_cast<float>(p00[c]) * (1.0f - tx) + static_cast<float>(p10[c]) * tx;
                const float bottom = static_cast<float>(p01[c]) * (1.0f - tx) + static_cast<float>(p11[c]) * tx;
                dst[c] = static_cast<unsigned char>(
                    std::clamp(static_cast<int>(std::lround(top * (1.0f - ty) + bottom * ty)), 0, 255));
            }
        }
    }
}

void sharpenTextureRgba(std::vector<unsigned char>* rgba, int width, int height) {
    if (!rgba || !validDims(width, height)) return;
    const size_t pixel_count = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (rgba->size() < pixel_count * 4u) return;
    std::vector<float> luma(pixel_count);
    for (size_t i = 0; i < pixel_count; ++i) {
        const unsigned char* p = rgba->data() + i * 4u;
        luma[i] = 0.299f * static_cast<float>(p[0]) + 0.587f * static_cast<float>(p[1]) +
                  0.114f * static_cast<float>(p[2]);
    }
    std::vector<float> temp(pixel_count);
    for (int y = 0; y < height; ++y) {
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(width);
        for (int x = 0; x < width; ++x) {
            const int xl = std::max(0, x - 1);
            const int xr = std::min(width - 1, x + 1);
            temp[row + static_cast<size_t>(x)] =
                (luma[row + static_cast<size_t>(xl)] + 2.0f * luma[row + static_cast<size_t>(x)] +
                 luma[row + static_cast<size_t>(xr)]) *
                0.25f;
        }
    }
    std::vector<float> blurred(pixel_count);
    for (int y = 0; y < height; ++y) {
        const int yu = std::max(0, y - 1);
        const int yd = std::min(height - 1, y + 1);
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(width);
        const size_t row_u = static_cast<size_t>(yu) * static_cast<size_t>(width);
        const size_t row_d = static_cast<size_t>(yd) * static_cast<size_t>(width);
        for (int x = 0; x < width; ++x) {
            blurred[row + static_cast<size_t>(x)] =
                (temp[row_u + static_cast<size_t>(x)] + 2.0f * temp[row + static_cast<size_t>(x)] +
                 temp[row_d + static_cast<size_t>(x)]) *
                0.25f;
        }
    }
    constexpr float kNoiseThreshold = 2.0f;
    constexpr float kAmount = 0.95f;
    constexpr float kMaxDelta = 24.0f;
    for (size_t i = 0; i < pixel_count; ++i) {
        float detail = luma[i] - blurred[i];
        const float magnitude = std::fabs(detail);
        float delta = 0.0f;
        if (magnitude > kNoiseThreshold) {
            delta = (magnitude - kNoiseThreshold) * (detail >= 0.0f ? 1.0f : -1.0f) * kAmount;
            delta = std::clamp(delta, -kMaxDelta, kMaxDelta);
        }
        if (delta == 0.0f) continue;
        unsigned char* p = rgba->data() + i * 4u;
        p[0] = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(static_cast<float>(p[0]) + delta)), 0, 255));
        p[1] = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(static_cast<float>(p[1]) + delta)), 0, 255));
        p[2] = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(static_cast<float>(p[2]) + delta)), 0, 255));
    }
}

bool resizeTextureAsset(TextureAssetData* data, int width, int height) {
    if (!data || !validDims(width, height)) return false;
    if (!textureAssetEnsureSource(data)) return false;
    std::vector<unsigned char> resized_base;
    resampleTextureRgba(data->source_pixels, data->source_width, data->source_height, width, height, &resized_base);
    if (resized_base.empty()) return false;
    const int old_width = data->width;
    const int old_height = data->height;
    resampleDerivedLayer(&data->normal_pixels, old_width, old_height, width, height);
    resampleDerivedLayer(&data->roughness_pixels, old_width, old_height, width, height);
    data->pixels.swap(resized_base);
    data->width = width;
    data->height = height;
    return true;
}

bool makeTextureSquare(TextureAssetData* data, bool crop) {
    if (!data || !textureAssetEnsureSource(data)) return false;
    const int old_width = data->width;
    const int old_height = data->height;
    if (crop) {
        if (data->source_width != data->source_height) {
            const int side = std::min(data->source_width, data->source_height);
            const int offset_x = (data->source_width - side) / 2;
            const int offset_y = (data->source_height - side) / 2;
            std::vector<unsigned char> cropped(layerBytes(side, side));
            for (int y = 0; y < side; ++y) {
                const unsigned char* src_row =
                    data->source_pixels.data() +
                    (static_cast<size_t>(offset_y + y) * static_cast<size_t>(data->source_width) +
                     static_cast<size_t>(offset_x)) * 4u;
                std::memcpy(cropped.data() + static_cast<size_t>(y) * static_cast<size_t>(side) * 4u, src_row,
                            static_cast<size_t>(side) * 4u);
            }
            data->source_pixels.swap(cropped);
            data->source_width = side;
            data->source_height = side;
        }
        int target = std::min(old_width, old_height);
        if (target <= 0) target = data->source_width;
        target = std::clamp(target, 1, kMaxDimension);
        std::vector<unsigned char> resized_base;
        resampleTextureRgba(data->source_pixels, data->source_width, data->source_height, target, target, &resized_base);
        if (resized_base.empty()) return false;
        resampleDerivedLayer(&data->normal_pixels, old_width, old_height, target, target);
        resampleDerivedLayer(&data->roughness_pixels, old_width, old_height, target, target);
        data->pixels.swap(resized_base);
        data->width = target;
        data->height = target;
        return true;
    }
    if (data->source_width != data->source_height) {
        const int side = std::max(data->source_width, data->source_height);
        std::vector<unsigned char> stretched;
        resampleTextureRgba(data->source_pixels, data->source_width, data->source_height, side, side, &stretched);
        if (stretched.empty()) return false;
        data->source_pixels.swap(stretched);
        data->source_width = side;
        data->source_height = side;
    }
    int target = std::max(old_width, old_height);
    if (target <= 0) target = data->source_width;
    target = std::clamp(target, 1, kMaxDimension);
    std::vector<unsigned char> resized_base;
    resampleTextureRgba(data->source_pixels, data->source_width, data->source_height, target, target, &resized_base);
    if (resized_base.empty()) return false;
    resampleDerivedLayer(&data->normal_pixels, old_width, old_height, target, target);
    resampleDerivedLayer(&data->roughness_pixels, old_width, old_height, target, target);
    data->pixels.swap(resized_base);
    data->width = target;
    data->height = target;
    return true;
}

bool cropTextureAsset(TextureAssetData* data, float u0, float v0, float u1, float v1) {
    if (!data || !textureAssetEnsureSource(data)) return false;
    u0 = std::clamp(u0, 0.0f, 1.0f);
    v0 = std::clamp(v0, 0.0f, 1.0f);
    u1 = std::clamp(u1, 0.0f, 1.0f);
    v1 = std::clamp(v1, 0.0f, 1.0f);
    if (u1 - u0 < 0.01f || v1 - v0 < 0.01f) return false;
    const int old_width = data->width;
    const int old_height = data->height;
    const int source_width = data->source_width;
    const int source_height = data->source_height;
    const int sx0 = std::clamp(static_cast<int>(std::floor(u0 * static_cast<float>(source_width))), 0, source_width - 1);
    const int sy0 = std::clamp(static_cast<int>(std::floor(v0 * static_cast<float>(source_height))), 0, source_height - 1);
    const int sx1 = std::clamp(static_cast<int>(std::ceil(u1 * static_cast<float>(source_width))), sx0 + 1, source_width);
    const int sy1 = std::clamp(static_cast<int>(std::ceil(v1 * static_cast<float>(source_height))), sy0 + 1, source_height);
    const int crop_w = sx1 - sx0;
    const int crop_h = sy1 - sy0;
    std::vector<unsigned char> cropped_source(layerBytes(crop_w, crop_h));
    for (int y = 0; y < crop_h; ++y) {
        const unsigned char* src_row =
            data->source_pixels.data() +
            (static_cast<size_t>(sy0 + y) * static_cast<size_t>(source_width) + static_cast<size_t>(sx0)) * 4u;
        std::memcpy(cropped_source.data() + static_cast<size_t>(y) * static_cast<size_t>(crop_w) * 4u, src_row,
                    static_cast<size_t>(crop_w) * 4u);
    }
    int target_w = std::clamp(static_cast<int>(std::lround((u1 - u0) * static_cast<float>(old_width))), 1,
                              kMaxDimension);
    int target_h = std::clamp(static_cast<int>(std::lround((v1 - v0) * static_cast<float>(old_height))), 1,
                              kMaxDimension);
    if (old_width <= 0 || old_height <= 0) {
        target_w = std::clamp(crop_w, 1, kMaxDimension);
        target_h = std::clamp(crop_h, 1, kMaxDimension);
    }
    auto cropDerived = [&](std::vector<unsigned char>* layer) {
        if (!layer || layer->empty() || old_width <= 0 || old_height <= 0) return;
        if (layer->size() != layerBytes(old_width, old_height)) return;
        const int ox0 =
            std::clamp(static_cast<int>(std::floor(u0 * static_cast<float>(old_width))), 0, old_width - 1);
        const int oy0 =
            std::clamp(static_cast<int>(std::floor(v0 * static_cast<float>(old_height))), 0, old_height - 1);
        const int ox1 =
            std::clamp(static_cast<int>(std::ceil(u1 * static_cast<float>(old_width))), ox0 + 1, old_width);
        const int oy1 =
            std::clamp(static_cast<int>(std::ceil(v1 * static_cast<float>(old_height))), oy0 + 1, old_height);
        const int part_w = ox1 - ox0;
        const int part_h = oy1 - oy0;
        std::vector<unsigned char> cropped(layerBytes(part_w, part_h));
        for (int y = 0; y < part_h; ++y) {
            const unsigned char* src_row =
                layer->data() +
                (static_cast<size_t>(oy0 + y) * static_cast<size_t>(old_width) + static_cast<size_t>(ox0)) * 4u;
            std::memcpy(cropped.data() + static_cast<size_t>(y) * static_cast<size_t>(part_w) * 4u, src_row,
                        static_cast<size_t>(part_w) * 4u);
        }
        std::vector<unsigned char> resampled;
        resampleTextureRgba(cropped, part_w, part_h, target_w, target_h, &resampled);
        if (!resampled.empty()) layer->swap(resampled);
    };
    cropDerived(&data->normal_pixels);
    cropDerived(&data->roughness_pixels);
    std::vector<unsigned char> resized_base;
    resampleTextureRgba(cropped_source, crop_w, crop_h, target_w, target_h, &resized_base);
    if (resized_base.empty()) return false;
    data->source_pixels.swap(cropped_source);
    data->source_width = crop_w;
    data->source_height = crop_h;
    data->pixels.swap(resized_base);
    data->width = target_w;
    data->height = target_h;
    return true;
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

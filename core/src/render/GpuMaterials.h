#pragma once

#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <charconv>
#include <filesystem>
#include "render/MeshAsset.h"
#include <unordered_map>

#include "render/Lighting.h"
#include "render/TextureAsset.h"
#include "scene/MaterialSlot.h"
#include "diagnostics/Log.h"

namespace cec {
namespace core {
namespace detail_rasterizergpu {

class GpuMaterials {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    using View = Ptr<ID3D11ShaderResourceView>;
    std::unordered_map<std::string, View> textures_;
    std::unordered_map<std::string, unsigned long long> embedded_frames_;
    unsigned long long frame_ = 0;
    Ptr<ID3D11SamplerState> sampler_;
    View white_;
    View flat_normal_;
    View probes_;
    unsigned long long revision_ = 0;
    unsigned long long texture_revision_ = 0;
    std::string root_;
    int missing_ = 0;

    static bool decode(const std::filesystem::path& path, UINT& w, UINT& h, std::vector<unsigned char>& pixels,
                       const std::vector<unsigned char>* image) {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        struct Scope { bool owns; ~Scope() { if (owns) CoUninitialize(); } } scope{SUCCEEDED(init)};
        Ptr<IWICImagingFactory> factory;
        Ptr<IWICStream> stream;
        Ptr<IWICBitmapDecoder> decoder;
        Ptr<IWICBitmapFrameDecode> frame;
        Ptr<IWICFormatConverter> converter;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return false;
        if (image) {
            if (image->empty() || image->size() > 128u * 1024 * 1024 || FAILED(factory->CreateStream(&stream)) ||
                FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(image->data()), static_cast<DWORD>(image->size()))) ||
                FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder))) return false;
        } else if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                            WICDecodeMetadataCacheOnLoad, &decoder))) return false;
        if (FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h || w > 8192 || h > 8192 ||
            FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
        pixels.resize(size_t(w) * h * 4);
        return SUCCEEDED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(pixels.size()), pixels.data()));
    }

    ID3D11ShaderResourceView* texture(ID3D11Device* dev, ID3D11DeviceContext* ctx, const std::string& name, bool srgb,
                                      const MeshAsset* mesh = nullptr, bool material_texture = false) {
        namespace fs = std::filesystem;
        if (name.empty()) return nullptr;
        std::string base_name;
        int layer = kTextureLayerColor;
        splitTextureReference(name, &base_name, &layer);
        const std::vector<unsigned char>* image = nullptr;
        std::string key = (srgb ? "c:" : "d:") + name;
        if (base_name.rfind("glb:image/", 0) == 0) {
            unsigned index = 0;
            const auto end = base_name.data() + base_name.size();
            const auto parsed = std::from_chars(base_name.data() + 10, end, index);
            if (!mesh || parsed.ec != std::errc{} || parsed.ptr != end || index >= mesh->images.size()) return nullptr;
            image = &mesh->images[index];
            key += ":" + std::to_string(mesh->content_id);
            embedded_frames_[key] = frame_;
        }
        auto [it, inserted] = textures_.try_emplace(key);
        if (!inserted) return it->second.Get();
        const auto path = image ? fs::path() : fs::u8path(base_name).lexically_normal();
        if (!image && (root_.empty() || path.empty() || path.has_root_path() || *path.begin() == "..")) {
            ++missing_;
            LOG_FILE_WARN("Material texture unavailable: {}", name);
            return nullptr;
        }
        UINT w = 0, h = 0;
        std::vector<unsigned char> pixels;
        bool decoded = false;
        if (image) {
            decoded = decode(fs::path(), w, h, pixels, image);
        } else {
            const std::string abs_path = (fs::u8path(root_) / path).u8string();
            if (isTextureAssetReference(base_name)) {
                int layer_w = 0;
                int layer_h = 0;
                std::string layer_error;
                if (loadTextureLayer(abs_path, layer, &pixels, &layer_w, &layer_h, &layer_error)) {
                    w = static_cast<UINT>(layer_w);
                    h = static_cast<UINT>(layer_h);
                    decoded = true;
                }
            } else if (!material_texture) {
                decoded = decode(fs::u8path(abs_path), w, h, pixels, nullptr);
            } else {
                LOG_FILE_WARN("Material texture rejected (not imported .pdtexture): {}", name);
            }
        }
        if (!decoded) {
            ++missing_;
            LOG_FILE_WARN("Material texture unavailable: {}", name);
            return nullptr;
        }
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = w; desc.Height = h; desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        Ptr<ID3D11Texture2D> tex;
        if (FAILED(dev->CreateTexture2D(&desc, nullptr, &tex)) ||
            FAILED(dev->CreateShaderResourceView(tex.Get(), nullptr, &it->second))) { ++missing_; return nullptr; }
        ctx->UpdateSubresource(tex.Get(), 0, nullptr, pixels.data(), 4 * w, 0);
        ctx->GenerateMips(it->second.Get());
        return it->second.Get();
    }
    void createSolid(ID3D11Device* dev, ID3D11DeviceContext* ctx, View* view, unsigned char r, unsigned char g,
                     unsigned char b, unsigned char a) {
        if (*view) return;
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = desc.Height = 1;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        unsigned char pixel[4] = {r, g, b, a};
        D3D11_SUBRESOURCE_DATA data{pixel, 4, 0};
        Ptr<ID3D11Texture2D> tex;
        if (SUCCEEDED(dev->CreateTexture2D(&desc, &data, &tex))) {
            dev->CreateShaderResourceView(tex.Get(), nullptr, view->GetAddressOf());
        }
    }
public:
    int missing() const { return missing_; }
    void clear() { textures_.clear(); embedded_frames_.clear(); root_.clear(); revision_ = 0; probes_.Reset(); missing_ = 0; }
    void beginFrame(unsigned long long frame) {
        frame_ = frame;
        for (auto it = embedded_frames_.begin(); it != embedded_frames_.end();) {
            if (frame - it->second > 2) {
                textures_.erase(it->first);
                it = embedded_frames_.erase(it);
            } else ++it;
        }
    }
    // 绑定材质槽贴图到 t16..t23；缺失或空路径绑定默认白图/默认法线图。
    int bindMaterialTextures(ID3D11Device* dev, ID3D11DeviceContext* ctx,
                             const std::vector<MaterialTextureBinding>& slots, const MeshAsset* mesh) {
        if (!sampler_) {
            D3D11_SAMPLER_DESC s = {};
            s.Filter = D3D11_FILTER_ANISOTROPIC;
            s.MaxAnisotropy = 8; s.MaxLOD = D3D11_FLOAT32_MAX;
            s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
            s.ComparisonFunc = D3D11_COMPARISON_NEVER;
            dev->CreateSamplerState(&s, &sampler_);
        }
        createSolid(dev, ctx, &white_, 255, 255, 255, 255);
        createSolid(dev, ctx, &flat_normal_, 128, 128, 255, 255);
        ID3D11ShaderResourceView* views[kMaxMaterialTextures] = {};
        int bound = 0;
        for (int i = 0; i < kMaxMaterialTextures; ++i) {
            ID3D11ShaderResourceView* view = nullptr;
            if (i < static_cast<int>(slots.size()) && !slots[static_cast<size_t>(i)].path.empty()) {
                const MaterialTextureBinding& slot = slots[static_cast<size_t>(i)];
                view = texture(dev, ctx, slot.path, slot.srgb, mesh, true);
                if (view) ++bound;
            }
            if (!view) {
                const bool flat = i < static_cast<int>(slots.size()) && slots[static_cast<size_t>(i)].normal_map;
                view = flat ? flat_normal_.Get() : white_.Get();
            }
            views[i] = view;
        }
        ctx->PSSetShaderResources(16, kMaxMaterialTextures, views);
        ctx->PSSetSamplers(3, 1, sampler_.GetAddressOf());
        return bound;
    }
    void prepare(ID3D11Device* dev, ID3D11DeviceContext* ctx, const std::string& root) {
        const unsigned long long tex_rev = textureAssetRevision();
        if (root_ != root || texture_revision_ != tex_rev) {
            clear();
            root_ = root;
            texture_revision_ = tex_rev;
        }
        if (!sampler_) {
            D3D11_SAMPLER_DESC s = {};
            s.Filter = D3D11_FILTER_ANISOTROPIC;
            s.MaxAnisotropy = 8; s.MaxLOD = D3D11_FLOAT32_MAX;
            s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
            s.ComparisonFunc = D3D11_COMPARISON_NEVER;
            dev->CreateSamplerState(&s, &sampler_);
        }
        ctx->PSSetSamplers(3, 1, sampler_.GetAddressOf());
    }
    int bind(ID3D11Device* dev, ID3D11DeviceContext* ctx, const Surface& m, bool depth) {
        ID3D11ShaderResourceView* views[] = {texture(dev, ctx, m.color_map, true, nullptr, true),
            depth ? nullptr : texture(dev, ctx, m.normal_map, false, nullptr, true),
            depth ? nullptr : texture(dev, ctx, m.orm_map, false, nullptr, true)};
        ctx->PSSetShaderResources(10, 3, views);
        ctx->PSSetSamplers(3, 1, sampler_.GetAddressOf());
        return (views[0] ? 1 : 0) | (views[1] ? 2 : 0) | (views[2] ? 4 : 0);
    }
    template<class Frame> void environment(ID3D11Device* dev, ID3D11DeviceContext* ctx, const ShadeEnv& env, Frame& cb) {
        prepare(dev,ctx,env.asset_root);
        auto* sky = texture(dev,ctx,env.environment_map,true);
        cb.environment = Vec4(env.environment_rotation, env.environment_strength, sky ? 1.0f : 0.0f, env.sky_visible ? 1.0f : 0.0f);
        const auto* v = env.probes;
        if (v && v->valid() && v->revision != revision_) {
            probes_.Reset();
            D3D11_BUFFER_DESC desc = {};
            desc.ByteWidth = sizeof(LightProbe) * ProbeVolume::count;
            desc.StructureByteStride = sizeof(LightProbe);
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            D3D11_SUBRESOURCE_DATA input{v->data.data(), 0, 0};
            Ptr<ID3D11Buffer> buffer;
            if (SUCCEEDED(dev->CreateBuffer(&desc, &input, &buffer)) &&
                SUCCEEDED(dev->CreateShaderResourceView(buffer.Get(), nullptr, &probes_))) revision_ = v->revision;
        }
        if (v && probes_) {
            cb.probe_origin = Vec4(v->origin, env.graphics.indirect ? 1.0f : 0.0f);
            cb.probe_step = Vec4(v->spacing, env.graphics.reflections ? 1.0f : 0.0f);
        }
        ID3D11ShaderResourceView* views[] = {sky, v ? probes_.Get() : nullptr};
        ctx->PSSetShaderResources(13, 2, views);
    }
};

}  // namespace detail_rasterizergpu
}  // namespace core
}  // namespace cec

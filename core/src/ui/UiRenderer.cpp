// GPU 版 UI 渲染：面板/文字/图形统一变成三角形，由显卡绘制。
// 文字不从 GDI 直接刷屏，而是把字形预栅格化进一张图集（每字形只做一次），
// 之后每帧只是往顶点缓冲里塞几个四边形。

#include "ui/UiRenderer.h"

#define NOMINMAX
#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <dwrite_2.h>

#include <cmath>
#include <cstring>

#include "diagnostics/Log.h"
#include "render/ShaderManager.h"

namespace cec {
namespace core {

namespace detail_uirenderer {

const int kAtlasSize = 1024;

template <typename T>
void releasePtr(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

void unpackArgb(unsigned int argb, float out[4]) {
    out[0] = static_cast<float>((argb >> 16) & 0xFF) / 255.0f;
    out[1] = static_cast<float>((argb >> 8) & 0xFF) / 255.0f;
    out[2] = static_cast<float>(argb & 0xFF) / 255.0f;
    out[3] = static_cast<float>((argb >> 24) & 0xFF) / 255.0f;
}

const wchar_t* pickUiFont(HDC dc) {
    static std::wstring cached;
    if (!cached.empty()) return cached.c_str();
    const wchar_t* candidates[] = {L"Microsoft YaHei UI", L"Microsoft YaHei", L"Segoe UI"};
    for (const wchar_t* name : candidates) {
        LOGFONTW query = {};
        query.lfCharSet = DEFAULT_CHARSET;
        lstrcpynW(query.lfFaceName, name, LF_FACESIZE);
        bool found = false;
        auto proc = [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM param) -> int {
            *reinterpret_cast<bool*>(param) = true;
            return 0;
        };
        EnumFontFamiliesExW(dc, &query, proc, reinterpret_cast<LPARAM>(&found), 0);
        if (found) {
            cached = name;
            return cached.c_str();
        }
    }
    cached = L"Segoe UI";
    return cached.c_str();
}

}  // namespace detail_uirenderer
using namespace detail_uirenderer;

bool UiRenderer::init(void* device, void* context) {
    auto* dev = static_cast<ID3D11Device*>(device);
    auto* ctx = static_cast<ID3D11DeviceContext*>(context);
    if (!dev || !ctx) return false;
    device_ = dev;
    context_ = ctx;
    if (!createPipelines()) {
        shutdown();
        return false;
    }
    initDirectWrite();

    atlas_w_ = kAtlasSize;
    atlas_h_ = kAtlasSize;
    atlas_pixels_.assign(static_cast<size_t>(atlas_w_) * atlas_h_, 0u);
    // 左上角 1x1 留白：用来画纯色图元（采样到白色、alpha=1），其余区域保持透明避免字形采样溢出
    atlas_pixels_[0] = 0xFFFFFFFFu;
    atlas_x_ = 2;
    atlas_y_ = 0;
    atlas_row_h_ = 1;

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(atlas_w_);
    td.Height = static_cast<UINT>(atlas_h_);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, &texture))) {
        shutdown();
        return false;
    }
    atlas_texture_ = texture;
    if (FAILED(dev->CreateShaderResourceView(texture, nullptr, reinterpret_cast<ID3D11ShaderResourceView**>(&atlas_srv_)))) {
        shutdown();
        return false;
    }

    image_w_ = 1024;
    image_h_ = 1024;
    image_pixels_.assign(static_cast<size_t>(image_w_) * static_cast<size_t>(image_h_), 0u);
    D3D11_TEXTURE2D_DESC itd = td;
    itd.Width = static_cast<UINT>(image_w_);
    itd.Height = static_cast<UINT>(image_h_);
    ID3D11Texture2D* image_texture = nullptr;
    if (FAILED(dev->CreateTexture2D(&itd, nullptr, &image_texture))) {
        shutdown();
        return false;
    }
    image_texture_ = image_texture;
    if (FAILED(dev->CreateShaderResourceView(image_texture, nullptr,
                                             reinterpret_cast<ID3D11ShaderResourceView**>(&image_srv_)))) {
        shutdown();
        return false;
    }

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11SamplerState* sampler = nullptr;
    if (FAILED(dev->CreateSamplerState(&sd, &sampler))) {
        shutdown();
        return false;
    }
    sampler_ = sampler;

    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ID3D11BlendState* blend = nullptr;
    if (FAILED(dev->CreateBlendState(&bd, &blend))) {
        shutdown();
        return false;
    }
    blend_state_ = blend;

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.ScissorEnable = FALSE;
    ID3D11RasterizerState* rs = nullptr;
    if (FAILED(dev->CreateRasterizerState(&rd, &rs))) {
        shutdown();
        return false;
    }
    raster_state_ = rs;

    available_ = true;
    LOG_FILE_INFO("UI renderer ready (GPU glyph atlas {}x{})", atlas_w_, atlas_h_);
    return true;
}

bool UiRenderer::createPipelines() {
    auto* dev = static_cast<ID3D11Device*>(device_);
    ID3DBlob* vs_blob = nullptr;
    ID3DBlob* ps_blob = nullptr;
    const ShaderManager shaders;
    if (!shaders.load("VS_Ui", "vs_5_0", &vs_blob)) return false;
    if (FAILED(dev->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr,
                                       reinterpret_cast<ID3D11VertexShader**>(&vertex_shader_)))) {
        vs_blob->Release();
        return false;
    }
    const D3D11_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(dev->CreateInputLayout(layout, 5, vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(),
                                      reinterpret_cast<ID3D11InputLayout**>(&input_layout_)))) {
        vs_blob->Release();
        return false;
    }
    vs_blob->Release();

    if (!shaders.load("PS_Ui", "ps_5_0", &ps_blob)) return false;
    if (FAILED(dev->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr,
                                      reinterpret_cast<ID3D11PixelShader**>(&pixel_shader_)))) {
        ps_blob->Release();
        return false;
    }
    ps_blob->Release();

    D3D11_BUFFER_DESC vbd = {};
    vbd.Usage = D3D11_USAGE_DYNAMIC;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    vbd.ByteWidth = sizeof(Vertex) * 65536 * 3;
    vertex_capacity_ = 65536 * 3;
    if (FAILED(dev->CreateBuffer(&vbd, nullptr, reinterpret_cast<ID3D11Buffer**>(&vertex_buffer_)))) return false;
    return true;
}

void UiRenderer::uploadAtlasIfDirty() {
    if (!atlas_dirty_ || !atlas_texture_) return;
    auto* ctx = static_cast<ID3D11DeviceContext*>(context_);
    ctx->UpdateSubresource(static_cast<ID3D11Texture2D*>(atlas_texture_), 0, nullptr, atlas_pixels_.data(),
                           static_cast<UINT>(atlas_w_) * 4, 0);
    atlas_dirty_ = false;
}

void UiRenderer::uploadImagesIfDirty() {
    if (!image_dirty_ || !image_texture_) return;
    auto* ctx = static_cast<ID3D11DeviceContext*>(context_);
    ctx->UpdateSubresource(static_cast<ID3D11Texture2D*>(image_texture_), 0, nullptr, image_pixels_.data(),
                           static_cast<UINT>(image_w_) * 4, 0);
    image_dirty_ = false;
}

bool UiRenderer::uploadImage(int image_id, int width, int height, const unsigned char* bgra) {
    if (!available_ || !image_texture_ || !bgra || width <= 0 || height <= 0) return false;
    if (width > image_w_ || height > image_h_) return false;
    ImageSlot* slot = nullptr;
    for (ImageSlot& item : image_slots_) {
        if (item.id == image_id) {
            slot = &item;
            break;
        }
    }
    auto allocate = [&]() -> bool {
        if (image_x_ + width + 1 > image_w_) {
            image_x_ = 0;
            image_y_ += image_row_h_ + 1;
            image_row_h_ = 0;
        }
        if (image_y_ + height + 1 > image_h_) return false;
        if (!slot) {
            image_slots_.push_back(ImageSlot{image_id, image_x_, image_y_, width, height});
            slot = &image_slots_.back();
        } else {
            slot->x = image_x_;
            slot->y = image_y_;
            slot->w = width;
            slot->h = height;
        }
        image_x_ += width + 1;
        if (height > image_row_h_) image_row_h_ = height;
        return true;
    };
    if (!slot || slot->w != width || slot->h != height) {
        if (!allocate()) return false;
    }
    for (int row = 0; row < height; ++row) {
        const unsigned char* src = bgra + static_cast<size_t>(row) * static_cast<size_t>(width) * 4u;
        unsigned int* dst =
            image_pixels_.data() + static_cast<size_t>(slot->y + row) * static_cast<size_t>(image_w_) + slot->x;
        std::memcpy(dst, src, static_cast<size_t>(width) * 4u);
    }
    image_dirty_ = true;
    return true;
}

void UiRenderer::drawImage(int image_id, float x, float y, float w, float h) {
    if (!available_ || image_w_ <= 0 || image_h_ <= 0) return;
    for (const ImageSlot& slot : image_slots_) {
        if (slot.id != image_id) continue;
        const float u0 = static_cast<float>(slot.x) / static_cast<float>(image_w_);
        const float v0 = static_cast<float>(slot.y) / static_cast<float>(image_h_);
        const float u1 = static_cast<float>(slot.x + slot.w) / static_cast<float>(image_w_);
        const float v1 = static_cast<float>(slot.y + slot.h) / static_cast<float>(image_h_);
        pushQuadUv(x, y, x + w, y + h, u0, v0, u1, v1, 0xFFFFFFFFu, 1.0f);
        return;
    }
}

void UiRenderer::shutdown() {
    shutdownDirectWrite();
    releasePtr(reinterpret_cast<ID3D11SamplerState*&>(sampler_));
    releasePtr(reinterpret_cast<ID3D11ShaderResourceView*&>(image_srv_));
    releasePtr(reinterpret_cast<ID3D11Texture2D*&>(image_texture_));
    releasePtr(reinterpret_cast<ID3D11ShaderResourceView*&>(atlas_srv_));
    releasePtr(reinterpret_cast<ID3D11Texture2D*&>(atlas_texture_));
    releasePtr(reinterpret_cast<ID3D11RasterizerState*&>(raster_state_));
    releasePtr(reinterpret_cast<ID3D11BlendState*&>(blend_state_));
    releasePtr(reinterpret_cast<ID3D11Buffer*&>(vertex_buffer_));
    releasePtr(reinterpret_cast<ID3D11InputLayout*&>(input_layout_));
    releasePtr(reinterpret_cast<ID3D11PixelShader*&>(pixel_shader_));
    releasePtr(reinterpret_cast<ID3D11VertexShader*&>(vertex_shader_));
    glyphs_.clear();
    vertices_.clear();
    atlas_pixels_.clear();
    image_pixels_.clear();
    image_slots_.clear();
    image_w_ = 0;
    image_h_ = 0;
    image_x_ = 0;
    image_y_ = 0;
    image_row_h_ = 0;
    image_dirty_ = false;
    available_ = false;
    device_ = nullptr;
    context_ = nullptr;
}

void UiRenderer::begin(int width, int height) {
    width_ = width;
    height_ = height;
    vertices_.clear();
    clearClipRect();
}

void UiRenderer::setClipRect(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) {
        clip_rect_[0] = 0.0f;
        clip_rect_[1] = 0.0f;
        clip_rect_[2] = 0.0f;
        clip_rect_[3] = 0.0f;
        return;
    }
    clip_rect_[0] = static_cast<float>(x);
    clip_rect_[1] = static_cast<float>(y);
    clip_rect_[2] = static_cast<float>(x + w);
    clip_rect_[3] = static_cast<float>(y + h);
}

void UiRenderer::clearClipRect() {
    clip_rect_[0] = -100000.0f;
    clip_rect_[1] = -100000.0f;
    clip_rect_[2] = 100000.0f;
    clip_rect_[3] = 100000.0f;
}

bool UiRenderer::ensureVertexCapacity(size_t required) {
    if (required <= static_cast<size_t>(vertex_capacity_)) return true;
    auto* dev = static_cast<ID3D11Device*>(device_);
    if (!dev) return false;
    size_t new_capacity = std::max<size_t>(65536u * 3u, static_cast<size_t>(std::max(0, vertex_capacity_)) * 2u);
    while (new_capacity < required) new_capacity *= 2u;
    releasePtr(reinterpret_cast<ID3D11Buffer*&>(vertex_buffer_));
    D3D11_BUFFER_DESC vbd = {};
    vbd.Usage = D3D11_USAGE_DYNAMIC;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    vbd.ByteWidth = static_cast<UINT>(sizeof(Vertex) * new_capacity);
    if (FAILED(dev->CreateBuffer(&vbd, nullptr, reinterpret_cast<ID3D11Buffer**>(&vertex_buffer_)))) {
        vertex_capacity_ = 0;
        return false;
    }
    vertex_capacity_ = static_cast<int>(new_capacity);
    vertices_.reserve(new_capacity);
    return true;
}

void UiRenderer::pushQuadUv(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                            unsigned int argb, float mode) {
    if (!available_) return;
    float color[4];
    unpackArgb(argb, color);
    const float inv_w = 2.0f / static_cast<float>(width_);
    const float inv_h = 2.0f / static_cast<float>(height_);
    auto push = [&](float x, float y, float u, float v) {
        Vertex vtx;
        vtx.pos[0] = x * inv_w - 1.0f;
        vtx.pos[1] = 1.0f - y * inv_h;
        vtx.uv[0] = u;
        vtx.uv[1] = v;
        vtx.color[0] = color[0];
        vtx.color[1] = color[1];
        vtx.color[2] = color[2];
        vtx.color[3] = color[3];
        vtx.mode = mode;
        for (int i = 0; i < 4; ++i) vtx.clip[i] = clip_rect_[i];
        vertices_.push_back(vtx);
    };
    push(x0, y0, u0, v0);
    push(x1, y0, u1, v0);
    push(x1, y1, u1, v1);
    push(x0, y0, u0, v0);
    push(x1, y1, u1, v1);
    push(x0, y1, u0, v1);
}

void UiRenderer::pushQuad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                          unsigned int argb) {
    pushQuadUv(x0, y0, x1, y1, u0 / static_cast<float>(atlas_w_), v0 / static_cast<float>(atlas_h_),
               u1 / static_cast<float>(atlas_w_), v1 / static_cast<float>(atlas_h_), argb, 0.0f);
}

void UiRenderer::pushTriangle(float x0, float y0, float x1, float y1, float x2, float y2, unsigned int argb) {
    if (!available_) return;
    float color[4];
    unpackArgb(argb, color);
    const float inv_w = 2.0f / static_cast<float>(width_);
    const float inv_h = 2.0f / static_cast<float>(height_);
    const float u = 1.0f / static_cast<float>(atlas_w_);
    const float v = 1.0f / static_cast<float>(atlas_h_);
    auto push = [&](float x, float y) {
        Vertex vtx;
        vtx.pos[0] = x * inv_w - 1.0f;
        vtx.pos[1] = 1.0f - y * inv_h;
        vtx.uv[0] = u;
        vtx.uv[1] = v;
        vtx.color[0] = color[0];
        vtx.color[1] = color[1];
        vtx.color[2] = color[2];
        vtx.color[3] = color[3];
        vtx.mode = 0.0f;
        for (int i = 0; i < 4; ++i) vtx.clip[i] = clip_rect_[i];
        vertices_.push_back(vtx);
    };
    push(x0, y0);
    push(x1, y1);
    push(x2, y2);
}

void UiRenderer::fillRect(float x, float y, float w, float h, unsigned int argb) {
    if (w <= 0.0f || h <= 0.0f) return;
    // 图集左上角 1x1 是纯白：取它的中心，避免采到相邻像素
    pushQuad(x, y, x + w, y + h, 0.5f, 0.5f, 0.5f, 0.5f, argb);
}

void UiRenderer::strokeRect(float x, float y, float w, float h, unsigned int argb) {
    if (w <= 0.0f || h <= 0.0f) return;
    fillRect(x, y, w, 1.0f, argb);
    fillRect(x, y + h - 1.0f, w, 1.0f, argb);
    fillRect(x, y, 1.0f, h, argb);
    fillRect(x + w - 1.0f, y, 1.0f, h, argb);
}

void UiRenderer::line(float x0, float y0, float x1, float y1, unsigned int argb) {
    if (!available_) return;
    float dx = x1 - x0;
    float dy = y1 - y0;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.01f) return;
    // 1 px 粗：沿法线各偏 0.5
    const float nx = -dy / len * 0.5f;
    const float ny = dx / len * 0.5f;
    float color[4];
    unpackArgb(argb, color);
    const float inv_w = 2.0f / static_cast<float>(width_);
    const float inv_h = 2.0f / static_cast<float>(height_);
    const float u = 1.0f / static_cast<float>(atlas_w_);
    const float v = 1.0f / static_cast<float>(atlas_h_);
    auto push = [&](float x, float y) {
        Vertex vtx;
        vtx.pos[0] = x * inv_w - 1.0f;
        vtx.pos[1] = 1.0f - y * inv_h;
        vtx.uv[0] = u;
        vtx.uv[1] = v;
        vtx.color[0] = color[0];
        vtx.color[1] = color[1];
        vtx.color[2] = color[2];
        vtx.color[3] = color[3];
        vtx.mode = 0.0f;
        for (int i = 0; i < 4; ++i) vtx.clip[i] = clip_rect_[i];
        vertices_.push_back(vtx);
    };
    push(x0 + nx, y0 + ny);
    push(x1 + nx, y1 + ny);
    push(x1 - nx, y1 - ny);
    push(x0 + nx, y0 + ny);
    push(x1 - nx, y1 - ny);
    push(x0 - nx, y0 - ny);
}

void UiRenderer::circle(float cx, float cy, float radius, unsigned int argb, bool filled, int segments) {
    if (!available_ || radius <= 0.0f) return;
    if (segments < 3) segments = 3;
    const float step = 6.2831853f / static_cast<float>(segments);
    for (int i = 0; i < segments; ++i) {
        const float a0 = step * static_cast<float>(i);
        const float a1 = step * static_cast<float>(i + 1);
        const float x0 = cx + std::cos(a0) * radius;
        const float y0 = cy + std::sin(a0) * radius;
        const float x1 = cx + std::cos(a1) * radius;
        const float y1 = cy + std::sin(a1) * radius;
        if (filled) {
            pushTriangle(cx, cy, x0, y0, x1, y1, argb);
        } else {
            line(x0, y0, x1, y1, argb);
        }
    }
}

std::vector<unsigned int> UiRenderer::decodeUtf8(const std::string& utf8) const {
    std::vector<unsigned int> out;
    size_t i = 0;
    while (i < utf8.size()) {
        const unsigned char c = static_cast<unsigned char>(utf8[i]);
        unsigned int cp = c;
        int extra = 0;
        if (c >= 0xF0) {
            cp = c & 0x07;
            extra = 3;
        } else if (c >= 0xE0) {
            cp = c & 0x0F;
            extra = 2;
        } else if (c >= 0xC0) {
            cp = c & 0x1F;
            extra = 1;
        }
        ++i;
        for (int k = 0; k < extra && i < utf8.size(); ++k, ++i) {
            cp = (cp << 6) | (static_cast<unsigned char>(utf8[i]) & 0x3F);
        }
        out.push_back(cp);
    }
    return out;
}
namespace detail_uirenderer {

// 每个 (size, bold) 的 ascent 缓存（TextOut 的 y 是文字框顶部，画字形需要基线）
std::vector<std::pair<int, int>> g_ascent_cache;

int ascentFor(int size, bool bold) {
    const int key = size * 2 + (bold ? 1 : 0);
    for (const auto& item : g_ascent_cache) {
        if (item.first == key) return item.second;
    }
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    HFONT font = CreateFontW(-size, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
                             pickUiFont(screen));
    HGDIOBJ old = SelectObject(dc, font);
    TEXTMETRICW tm = {};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    DeleteObject(font);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    const int ascent = static_cast<int>(tm.tmAscent);
    g_ascent_cache.emplace_back(key, ascent);
    return ascent;
}

}  // namespace detail_uirenderer
using namespace detail_uirenderer;

bool UiRenderer::initDirectWrite() {
    shutdownDirectWrite();
    IDWriteFactory* base = nullptr;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&base)))) {
        LOG_FILE_WARN("UI: DirectWrite factory unavailable, falling back to GDI glyphs");
        return false;
    }
    IDWriteFactory2* factory = nullptr;
    if (FAILED(base->QueryInterface(__uuidof(IDWriteFactory2), reinterpret_cast<void**>(&factory)))) {
        base->Release();
        LOG_FILE_WARN("UI: DirectWrite 2 unavailable, falling back to GDI glyphs");
        return false;
    }
    base->Release();

    IDWriteFontCollection* collection = nullptr;
    if (FAILED(factory->GetSystemFontCollection(&collection, FALSE))) {
        factory->Release();
        LOG_FILE_WARN("UI: DirectWrite font collection unavailable");
        return false;
    }
    const wchar_t* candidates[] = {L"Microsoft YaHei UI", L"Microsoft YaHei", L"Segoe UI"};
    IDWriteFontFamily* family = nullptr;
    for (const wchar_t* name : candidates) {
        UINT32 index = 0;
        BOOL exists = FALSE;
        if (SUCCEEDED(collection->FindFamilyName(name, &index, &exists)) && exists) {
            if (SUCCEEDED(collection->GetFontFamily(index, &family))) break;
        }
    }
    if (!family) {
        collection->Release();
        factory->Release();
        LOG_FILE_WARN("UI: DirectWrite font family unavailable");
        return false;
    }
    const DWRITE_FONT_WEIGHT weights[2] = {DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_WEIGHT_SEMI_BOLD};
    for (int i = 0; i < 2; ++i) {
        IDWriteFont* font = nullptr;
        if (FAILED(family->GetFirstMatchingFont(weights[i], DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                &font))) {
            continue;
        }
        IDWriteFontFace* face = nullptr;
        if (SUCCEEDED(font->CreateFontFace(&face))) dwrite_faces_[i] = face;
        font->Release();
    }
    family->Release();
    collection->Release();
    if (!dwrite_faces_[0] && !dwrite_faces_[1]) {
        factory->Release();
        LOG_FILE_WARN("UI: DirectWrite font face unavailable");
        return false;
    }
    if (!dwrite_faces_[0]) dwrite_faces_[0] = dwrite_faces_[1];
    if (!dwrite_faces_[1]) dwrite_faces_[1] = dwrite_faces_[0];
    if (dwrite_faces_[1] == dwrite_faces_[0]) {
        reinterpret_cast<IDWriteFontFace*>(dwrite_faces_[0])->AddRef();
    }
    dwrite_factory_ = factory;
    dwrite_ready_ = true;
    LOG_FILE_INFO("UI: DirectWrite glyph rasterizer ready");
    return true;
}

void UiRenderer::shutdownDirectWrite() {
    dwrite_ready_ = false;
    for (int i = 0; i < 2; ++i) {
        if (dwrite_faces_[i]) {
            reinterpret_cast<IDWriteFontFace*>(dwrite_faces_[i])->Release();
            dwrite_faces_[i] = nullptr;
        }
    }
    if (dwrite_factory_) {
        reinterpret_cast<IDWriteFactory2*>(dwrite_factory_)->Release();
        dwrite_factory_ = nullptr;
    }
}

int UiRenderer::textAscent(int size, bool bold) const {
    if (!dwrite_ready_) return 0;
    IDWriteFontFace* face = reinterpret_cast<IDWriteFontFace*>(dwrite_faces_[bold ? 1 : 0]);
    if (!face) return 0;
    DWRITE_FONT_METRICS metrics = {};
    face->GetMetrics(&metrics);
    if (metrics.designUnitsPerEm == 0) return 0;
    return static_cast<int>(std::lround(static_cast<float>(metrics.ascent) * static_cast<float>(size) /
                                       static_cast<float>(metrics.designUnitsPerEm)));
}

bool UiRenderer::rasterizeGlyphDirectWrite(int codepoint, int size, bool bold, Glyph* out) {
    IDWriteFontFace* face = reinterpret_cast<IDWriteFontFace*>(dwrite_faces_[bold ? 1 : 0]);
    IDWriteFactory2* factory = reinterpret_cast<IDWriteFactory2*>(dwrite_factory_);
    if (!face || !factory) return false;
    DWRITE_FONT_METRICS font_metrics = {};
    face->GetMetrics(&font_metrics);
    if (font_metrics.designUnitsPerEm == 0) return false;

    const UINT16 glyph_index = [&]() {
        const UINT32 ch = static_cast<UINT32>(codepoint);
        UINT16 index = 0;
        face->GetGlyphIndices(&ch, 1, &index);
        return index;
    }();
    DWRITE_GLYPH_METRICS glyph_metrics = {};
    if (FAILED(face->GetDesignGlyphMetrics(&glyph_index, 1, &glyph_metrics, FALSE))) return false;
    const float scale = static_cast<float>(size) / static_cast<float>(font_metrics.designUnitsPerEm);
    int advance = static_cast<int>(std::lround(static_cast<float>(glyph_metrics.advanceWidth) * scale));
    if (advance <= 0) advance = size / 2;
    if (glyph_index == 0) {
        out->width = 0;
        out->height = 0;
        out->advance = advance;
        out->bearing_x = 0;
        out->bearing_y = 0;
        out->u0 = out->v0 = 0.5f;
        out->u1 = out->v1 = 0.5f;
        return true;
    }

    FLOAT run_advance = static_cast<float>(glyph_metrics.advanceWidth) * scale;
    DWRITE_GLYPH_RUN run = {};
    run.fontFace = face;
    run.fontEmSize = static_cast<float>(size);
    run.glyphCount = 1;
    run.glyphIndices = &glyph_index;
    run.glyphAdvances = &run_advance;
    run.glyphOffsets = nullptr;
    run.isSideways = FALSE;
    run.bidiLevel = 0;

    IDWriteGlyphRunAnalysis* analysis = nullptr;
    const HRESULT hr = factory->CreateGlyphRunAnalysis(
        &run, nullptr, DWRITE_RENDERING_MODE_CLEARTYPE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL,
        DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE, 0.0f, 0.0f, &analysis);
    if (FAILED(hr) || !analysis) return false;

    RECT bounds = {};
    analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds);
    const int gw = bounds.right - bounds.left;
    const int gh = bounds.bottom - bounds.top;
    if (gw <= 0 || gh <= 0) {
        analysis->Release();
        out->width = 0;
        out->height = 0;
        out->advance = advance;
        out->bearing_x = 0;
        out->bearing_y = 0;
        out->u0 = out->v0 = 0.5f;
        out->u1 = out->v1 = 0.5f;
        return true;
    }

    std::vector<BYTE> subpixel(static_cast<size_t>(gw) * static_cast<size_t>(gh) * 3u, 0);
    const UINT32 buffer_size = static_cast<UINT32>(subpixel.size());
    if (FAILED(analysis->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds, subpixel.data(), buffer_size))) {
        analysis->Release();
        return false;
    }
    analysis->Release();

    if (atlas_pixels_.size() < static_cast<size_t>(atlas_w_) * static_cast<size_t>(atlas_h_)) {
        atlas_pixels_.assign(static_cast<size_t>(atlas_w_) * static_cast<size_t>(atlas_h_), 0u);
        atlas_pixels_[0] = 0xFFFFFFFFu;
        atlas_dirty_ = true;
    }
    if (atlas_x_ + gw + 1 > atlas_w_) {
        atlas_x_ = 0;
        atlas_y_ += atlas_row_h_ + 1;
        atlas_row_h_ = 0;
    }
    if (atlas_y_ + gh + 1 > atlas_h_) {
        std::fill(atlas_pixels_.begin(), atlas_pixels_.end(), 0u);
        atlas_pixels_[0] = 0xFFFFFFFFu;
        glyphs_.clear();
        atlas_x_ = 2;
        atlas_y_ = 0;
        atlas_row_h_ = 1;
    }

    auto coverageAt = [&](int x, int y) -> float {
        if (x < 0 || y < 0 || x >= gw || y >= gh) return 0.0f;
        const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(gw) + static_cast<size_t>(x)) * 3u;
        const float r = static_cast<float>(subpixel[idx + 0]);
        const float g = static_cast<float>(subpixel[idx + 1]);
        const float b = static_cast<float>(subpixel[idx + 2]);
        return (r + g + b) / (3.0f * 255.0f);
    };
    for (int y = 0; y < gh; ++y) {
        unsigned int* dst = atlas_pixels_.data() + static_cast<size_t>(atlas_y_ + y) * atlas_w_ + atlas_x_;
        for (int x = 0; x < gw; ++x) {
            const float raw = coverageAt(x, y);
            float c = (raw - 0.5f) * 1.4f + 0.5f;
            if (c < 0.0f) c = 0.0f;
            if (c > 1.0f) c = 1.0f;
            const unsigned int a = static_cast<unsigned int>(c * 255.0f + 0.5f);
            dst[x] = (a << 24) | 0x00FFFFFFu;
        }
    }

    out->u0 = static_cast<float>(atlas_x_);
    out->v0 = static_cast<float>(atlas_y_);
    out->u1 = static_cast<float>(atlas_x_ + gw);
    out->v1 = static_cast<float>(atlas_y_ + gh);
    out->width = gw;
    out->height = gh;
    out->advance = advance;
    out->bearing_x = bounds.left;
    out->bearing_y = -bounds.top;
    atlas_x_ += gw + 1;
    if (gh > atlas_row_h_) atlas_row_h_ = gh;
    atlas_dirty_ = true;
    return true;
}

bool UiRenderer::rasterizeGlyph(int codepoint, int size, bool bold, Glyph* out) {
    if (dwrite_ready_) {
        if (rasterizeGlyphDirectWrite(codepoint, size, bold, out)) return true;
    }
    return rasterizeGlyphGdi(codepoint, size, bold, out);
}

bool UiRenderer::rasterizeGlyphGdi(int codepoint, int size, bool bold, Glyph* out) {
    // 用「内存 DC + 32bpp DIB + TextOut」来栅格化单个字形。
    // 之前用 GetGlyphOutlineW(GGO_GRAY8_BITMAP) 会在部分中文字形上崩（0xC0000005），
    // 走 GDI 正常绘制路径最稳：白字画在黑色背景上，亮度就是覆盖度。
    if (!glyph_dc_) {
        HDC screen = GetDC(nullptr);
        HDC dc = CreateCompatibleDC(screen);
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = 96;
        info.bmiHeader.biHeight = -96;  // top-down
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, screen);
        if (!dib || !bits) {
            DeleteDC(dc);
            out->width = 0;
            out->height = 0;
            out->advance = size / 2;
            out->bearing_x = 0;
            out->bearing_y = 0;
            out->u0 = out->v0 = 0.5f;
            out->u1 = out->v1 = 0.5f;
            return false;
        }
        SelectObject(dc, dib);
        glyph_dc_ = dc;
        glyph_dib_ = dib;
        glyph_bits_ = static_cast<unsigned int*>(bits);
    }

    HDC dc = static_cast<HDC>(glyph_dc_);
    unsigned int* bits = glyph_bits_;
    const int kSize = 96;
    std::memset(bits, 0, static_cast<size_t>(kSize) * kSize * 4);

    HFONT font = CreateFontW(-size, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
                             pickUiFont(dc));
    HGDIOBJ old_font = SelectObject(dc, font);
    TEXTMETRICW tm = {};
    GetTextMetricsW(dc, &tm);
    const int ascent = static_cast<int>(tm.tmAscent);

    const int pad = 8;
    wchar_t ch = static_cast<wchar_t>(codepoint);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    TextOutW(dc, pad, pad, &ch, 1);

    int advance = 0;
    GetCharWidth32W(dc, static_cast<UINT>(ch), static_cast<UINT>(ch), &advance);
    if (advance <= 0) advance = size / 2;

    // 扫描墨迹包围盒（亮度即覆盖度）
    int min_x = kSize;
    int min_y = kSize;
    int max_x = -1;
    int max_y = -1;
    for (int y = 0; y < kSize; ++y) {
        const unsigned int* row = bits + static_cast<size_t>(y) * kSize;
        for (int x = 0; x < kSize; ++x) {
            if ((row[x] & 0xFF) > 2 || ((row[x] >> 8) & 0xFF) > 2 || ((row[x] >> 16) & 0xFF) > 2) {
                if (x < min_x) min_x = x;
                if (x > max_x) max_x = x;
                if (y < min_y) min_y = y;
                if (y > max_y) max_y = y;
            }
        }
    }

    SelectObject(dc, old_font);
    DeleteObject(font);

    if (max_x < min_x || max_y < min_y) {
        out->width = 0;
        out->height = 0;
        out->advance = advance;
        out->bearing_x = 0;
        out->bearing_y = 0;
        out->u0 = out->v0 = 0.5f;
        out->u1 = out->v1 = 0.5f;
        return false;
    }

    const int gw = max_x - min_x + 1;
    const int gh = max_y - min_y + 1;

    if (atlas_pixels_.size() < static_cast<size_t>(atlas_w_) * static_cast<size_t>(atlas_h_)) {
        atlas_pixels_.assign(static_cast<size_t>(atlas_w_) * static_cast<size_t>(atlas_h_), 0u);
        atlas_pixels_[0] = 0xFFFFFFFFu;
        atlas_dirty_ = true;
    }
    if (atlas_x_ + gw + 1 > atlas_w_) {
        atlas_x_ = 0;
        atlas_y_ += atlas_row_h_ + 1;
        atlas_row_h_ = 0;
    }
    if (atlas_y_ + gh + 1 > atlas_h_) {
        std::fill(atlas_pixels_.begin(), atlas_pixels_.end(), 0u);
        atlas_pixels_[0] = 0xFFFFFFFFu;
        glyphs_.clear();
        atlas_x_ = 2;
        atlas_y_ = 0;
        atlas_row_h_ = 1;
    }

    for (int y = 0; y < gh; ++y) {
        const unsigned int* src = bits + static_cast<size_t>(min_y + y) * kSize + min_x;
        unsigned int* dst = atlas_pixels_.data() + static_cast<size_t>(atlas_y_ + y) * atlas_w_ + atlas_x_;
        for (int x = 0; x < gw; ++x) {
            // 白色文字：取 G 通道作为灰度覆盖度，RGB 保持白色，仅 alpha 携带字形轮廓
            const unsigned int v = (src[x] >> 8) & 0xFF;
            const unsigned int a = v > 250 ? 255u : v;
            dst[x] = (a << 24) | 0x00FFFFFFu;
        }
    }

    out->u0 = static_cast<float>(atlas_x_);
    out->v0 = static_cast<float>(atlas_y_);
    out->u1 = static_cast<float>(atlas_x_ + gw);
    out->v1 = static_cast<float>(atlas_y_ + gh);
    out->width = gw;
    out->height = gh;
    out->advance = advance;
    out->bearing_x = min_x - pad;
    out->bearing_y = pad + ascent - min_y;
    atlas_x_ += gw + 1;
    if (gh > atlas_row_h_) atlas_row_h_ = gh;
    atlas_dirty_ = true;
    return true;
}

size_t UiRenderer::glyphIndex(int codepoint, int size, bool bold) {
    GlyphKey key;
    key.codepoint = codepoint;
    key.size = size;
    key.bold = bold;
    for (size_t i = 0; i < glyphs_.size(); ++i) {
        const GlyphKey& other = glyphs_[i].first;
        if (other.codepoint == key.codepoint && other.size == key.size && other.bold == key.bold) return i;
    }
    Glyph glyph;
    rasterizeGlyph(codepoint, size, bold, &glyph);
    glyphs_.emplace_back(key, glyph);
    return glyphs_.size() - 1;
}
float UiRenderer::textWidth(const std::string& utf8, int size, bool bold) {
    float width = 0.0f;
    for (int cp : decodeUtf8(utf8)) {
        const size_t index = glyphIndex(cp, size, bold);
        width += static_cast<float>(index < glyphs_.size() ? glyphs_[index].second.advance : size / 2);
    }
    return width;
}

float UiRenderer::text(float x, float y, const std::string& utf8, unsigned int argb, int size, bool bold,
                       int max_width) {
    if (!available_ || utf8.empty()) return 0.0f;
    const std::vector<unsigned int> cps = decodeUtf8(utf8);
    const int ascent = dwrite_ready_ ? textAscent(size, bold) : ascentFor(size, bold);

    size_t count = cps.size();
    bool truncated_field = false;
    if (max_width > 0) {
        std::vector<float> advances;
        advances.reserve(cps.size());
        float full_width = 0.0f;
        for (int cp : cps) {
            const size_t index = glyphIndex(cp, size, bold);
            const float advance = static_cast<float>(index < glyphs_.size() ? glyphs_[index].second.advance : size / 2);
            advances.push_back(advance);
            full_width += advance;
        }
        // 只在完整文本确实超出 max_width 时才省略；留 0.5px 容差避免取整误差误判。
        if (full_width > static_cast<float>(max_width) + 0.5f) {
            truncated_field = true;
            float ellipsis_width = 0.0f;
            for (int k = 0; k < 2; ++k) {
                const size_t dot_index = glyphIndex(static_cast<int>('.'), size, bold);
                ellipsis_width +=
                    static_cast<float>(dot_index < glyphs_.size() ? glyphs_[dot_index].second.advance : size / 2);
            }
            const float limit = std::max(0.0f, static_cast<float>(max_width) - ellipsis_width);
            float width = 0.0f;
            count = 0;
            for (size_t i = 0; i < cps.size(); ++i) {
                if (width + advances[i] > limit + 0.5f) break;
                width += advances[i];
                count = i + 1;
            }
        }
    }

    float pen = x;
    for (size_t i = 0; i < count; ++i) {
        const size_t index = glyphIndex(static_cast<int>(cps[i]), size, bold);
        if (index >= glyphs_.size()) continue;
        const Glyph glyph = glyphs_[index].second;  // 取副本：后续 glyphIndex 可能让 vector 扩容
        if (glyph.width > 0 && glyph.height > 0) {
            const float gx = pen + static_cast<float>(glyph.bearing_x);
            const float gy = y + static_cast<float>(ascent - glyph.bearing_y);
            pushQuad(gx, gy, gx + static_cast<float>(glyph.width), gy + static_cast<float>(glyph.height),
                     glyph.u0, glyph.v0, glyph.u1, glyph.v1, argb);
        }
        pen += static_cast<float>(glyph.advance);
    }
    if (truncated_field) {
        for (int k = 0; k < 2; ++k) {
            const size_t index = glyphIndex(static_cast<int>('.'), size, bold);
            if (index >= glyphs_.size()) break;
            const Glyph glyph = glyphs_[index].second;
            const float gx = pen + static_cast<float>(glyph.bearing_x);
            const float gy = y + static_cast<float>(ascent - glyph.bearing_y);
            if (glyph.width > 0) {
                pushQuad(gx, gy, gx + static_cast<float>(glyph.width), gy + static_cast<float>(glyph.height),
                         glyph.u0, glyph.v0, glyph.u1, glyph.v1, argb);
            }
            pen += static_cast<float>(glyph.advance);
        }
    }
    return pen - x;
}

bool UiRenderer::submit(void* rtv, int width, int height) {
    if (!available_ || !rtv || vertices_.empty() || width_ <= 0 || height_ <= 0) return false;
    if (!ensureVertexCapacity(vertices_.size())) return false;
    auto* ctx = static_cast<ID3D11DeviceContext*>(context_);
    auto* buffer = static_cast<ID3D11Buffer*>(vertex_buffer_);
    uploadAtlasIfDirty();
    uploadImagesIfDirty();

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(ctx->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    std::memcpy(mapped.pData, vertices_.data(), vertices_.size() * sizeof(Vertex));
    ctx->Unmap(buffer, 0);

    ID3D11RenderTargetView* target = static_cast<ID3D11RenderTargetView*>(rtv);
    ctx->OMSetRenderTargets(1, &target, nullptr);
    D3D11_VIEWPORT vp = {0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(static_cast<ID3D11RasterizerState*>(raster_state_));
    ctx->OMSetBlendState(static_cast<ID3D11BlendState*>(blend_state_), nullptr, 0xFFFFFFFF);
    ctx->OMSetDepthStencilState(nullptr, 0);

    const UINT stride = sizeof(Vertex);
    const UINT offset = 0;
    ctx->IASetVertexBuffers(0, 1, &buffer, &stride, &offset);
    ctx->IASetInputLayout(static_cast<ID3D11InputLayout*>(input_layout_));
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(static_cast<ID3D11VertexShader*>(vertex_shader_), nullptr, 0);
    ctx->PSSetShader(static_cast<ID3D11PixelShader*>(pixel_shader_), nullptr, 0);
    ID3D11ShaderResourceView* srvs[2] = {
        static_cast<ID3D11ShaderResourceView*>(atlas_srv_),
        static_cast<ID3D11ShaderResourceView*>(image_srv_),
    };
    ctx->PSSetShaderResources(0, 2, srvs);
    ID3D11SamplerState* sampler = static_cast<ID3D11SamplerState*>(sampler_);
    ctx->PSSetSamplers(0, 1, &sampler);
    ctx->Draw(static_cast<UINT>(vertices_.size()), 0);
    ++present_count_;
    return true;
}

}  // namespace core
}  // namespace cec

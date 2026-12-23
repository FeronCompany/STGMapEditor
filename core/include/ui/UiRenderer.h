#pragma once

#include <string>
#include <vector>

#include "Export.h"

namespace cec {
namespace core {

// UI 渲染器：面板、文字、图形统一由显卡绘制。
class CEC_CORE_API UiRenderer {
public:
    bool init(void* device, void* context);
    void shutdown();
    bool available() const { return available_; }

    void begin(int width, int height);
    // 设置/清除当前绘制裁剪矩形（屏幕像素坐标）；所有后续图元在像素着色阶段按该矩形裁剪。
    void setClipRect(int x, int y, int w, int h);
    void clearClipRect();
    // 轴对齐矩形填充（屏幕坐标，颜色为 0xAARRGGBB）
    void fillRect(float x, float y, float w, float h, unsigned int argb);
    // 圆角/普通描边：按四条边拆成矩形
    void strokeRect(float x, float y, float w, float h, unsigned int argb);
    // 任意线段（1 px 宽）
    void line(float x0, float y0, float x1, float y1, unsigned int argb);
    // 实心圆 / 圆环（segments 越大越圆）
    void circle(float cx, float cy, float radius, unsigned int argb, bool filled, int segments = 24);
    // 文字：size 为像素高度、bold 为粗体；返回绘制宽度
    float text(float x, float y, const std::string& utf8, unsigned int argb, int size, bool bold,
               int max_width = 0);
    // 文字宽度（不绘制）
    float textWidth(const std::string& utf8, int size, bool bold);
    // 上传/更新一张 BGRA 图像到独立图像图集（image_id 由调用方稳定复用）。
    bool uploadImage(int image_id, int width, int height, const unsigned char* bgra);
    // 绘制已上传图像到屏幕矩形。
    void drawImage(int image_id, float x, float y, float w, float h);
    // 把这一帧的 UI 画到给定的渲染目标（通常是交换链后台缓冲）
    bool submit(void* rtv, int width, int height);

    int vertexCount() const { return static_cast<int>(vertices_.size()); }
    // 成功提交次数：用于「GPU UI 一直没上屏就自动退回 GDI」的保险
    int presentCount() const { return present_count_; }

private:
    struct Vertex {
        float pos[2];
        float uv[2];
        float color[4];  // 直通 alpha（非预乘）
        float mode;      // 0 = 字形/纯色图集，1 = 图像图集
        float clip[4];   // 像素坐标裁剪矩形 x0,y0,x1,y1；无裁剪时为超大范围
    };

    struct ImageSlot {
        int id = 0;
        int x = 0, y = 0, w = 0, h = 0;
    };

    struct GlyphKey {
        int codepoint = 0;
        int size = 0;
        bool bold = false;
        bool operator<(const GlyphKey& o) const {
            if (codepoint != o.codepoint) return codepoint < o.codepoint;
            if (size != o.size) return size < o.size;
            return bold < o.bold;
        }
    };

    struct Glyph {
        float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;  // 图集坐标（像素）
        int width = 0, height = 0;                          // 位图尺寸
        int advance = 0;                                    // 步进（像素）
        int bearing_x = 0, bearing_y = 0;                   // 相对基线的偏移
    };

    void pushQuad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                  unsigned int argb);
    void pushQuadUv(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                    unsigned int argb, float mode);
    void pushTriangle(float x0, float y0, float x1, float y1, float x2, float y2, unsigned int argb);
    size_t glyphIndex(int codepoint, int size, bool bold);
    bool rasterizeGlyph(int codepoint, int size, bool bold, Glyph* out);
    bool rasterizeGlyphDirectWrite(int codepoint, int size, bool bold, Glyph* out);
    bool rasterizeGlyphGdi(int codepoint, int size, bool bold, Glyph* out);
    bool initDirectWrite();
    void shutdownDirectWrite();
    int textAscent(int size, bool bold) const;
    bool createPipelines();
    bool ensureVertexCapacity(size_t required);
    void uploadAtlasIfDirty();
    void uploadImagesIfDirty();
    std::vector<unsigned int> decodeUtf8(const std::string& utf8) const;

    void* device_ = nullptr;
    void* context_ = nullptr;
    void* vertex_shader_ = nullptr;
    void* pixel_shader_ = nullptr;
    void* input_layout_ = nullptr;
    void* vertex_buffer_ = nullptr;
    void* blend_state_ = nullptr;
    void* raster_state_ = nullptr;
    void* atlas_texture_ = nullptr;
    void* atlas_srv_ = nullptr;
    void* image_texture_ = nullptr;
    void* image_srv_ = nullptr;
    void* sampler_ = nullptr;
    int vertex_capacity_ = 0;
    float clip_rect_[4] = {-100000.0f, -100000.0f, 100000.0f, 100000.0f};

    std::vector<Vertex> vertices_;
    std::vector<unsigned int> atlas_pixels_;  // 1024x1024 BGRA
    int atlas_w_ = 0;
    int atlas_h_ = 0;
    int atlas_x_ = 0;  // 当前 shelf 的写入位置
    int atlas_y_ = 0;
    int atlas_row_h_ = 0;
    bool atlas_dirty_ = true;
    std::vector<unsigned int> image_pixels_;  // 512x512 BGRA
    int image_w_ = 0;
    int image_h_ = 0;
    int image_x_ = 0;
    int image_y_ = 0;
    int image_row_h_ = 0;
    bool image_dirty_ = false;
    std::vector<ImageSlot> image_slots_;
    std::vector<std::pair<GlyphKey, Glyph>> glyphs_;
    bool available_ = false;
    int present_count_ = 0;
    int width_ = 0;
    // 字形栅格化用的内存 DC + 32bpp DIB（只建一次）
    void* glyph_dc_ = nullptr;
    void* glyph_dib_ = nullptr;
    unsigned int* glyph_bits_ = nullptr;
    void* dwrite_factory_ = nullptr;
    void* dwrite_faces_[2] = {nullptr, nullptr};
    bool dwrite_ready_ = false;
    int height_ = 0;
};

}  // namespace core
}  // namespace cec

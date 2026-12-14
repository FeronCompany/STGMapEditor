#pragma once

#include <string>
#include <vector>

#include "cec/core/Camera.h"
#include "cec/core/Rasterizer.h"
#include "cec/core/Window.h"
#include "cec/core/World.h"

#include "I18n.h"
#include "Ui.h"
#include "cec/core/UiRenderer.h"

namespace cec {
namespace editor {

enum class ToolMode { Terrain = 0, Region, Object, Light };
enum class TransformMode { Move = 0, Rotate, Scale };

struct AppOptions {
    std::string screenshot_path;  // when set the editor renders one frame, dumps a PNG and exits
    int width = 1440;
    int height = 860;
    int seed = 20261213;
    int tool = 0;  // 0 terrain / 1 region / 2 object / 3 light
    Lang lang = Lang::Zh;
    bool lang_explicit = false;  // 命令行显式指定语言时不跟随系统
    float bench_seconds = 0.0f;  // >0 时取消帧率限制，跑指定秒数后输出帧耗时统计并退出
    int antialias = 1;           // 0 关闭 FXAA，便于对比与排查
    float target_fps = 120.0f;   // 帧率上限（软件光栅性能足够时可跑满；--fps 可调）
    bool ui_gdi = false;          // 强制用 GDI 画 UI（默认走 GPU）
    float camera_distance = 0.0f;  // >0 时覆盖初始相机距离（QA/截图用）
    float camera_target[3] = {0.0f, 0.0f, 0.0f};
    bool camera_target_set = false;
    float camera_pitch = -1.0f;  // >=0 时覆盖俯仰角（弧度）
    bool hidden = false;
};

class EditorApp {
public:
    int init(const AppOptions& options);
    int destroy();
    int run();

private:
    struct Rect {
        int x = 0, y = 0, w = 0, h = 0;
        bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    };

    struct Snapshot {
        std::vector<float> heights;
        std::vector<int> cells;
        Str label = Str::UndoSculpt;
    };

    void layout();
    void handleInput();
    void renderScene();
    void drawUi();
    static const char* toolLabel(ToolMode tool);
    void drawTopBar();
    void drawLeftPanel();
    void drawRightPanel();
    void drawBottomBar();
    void drawCanvasOverlays();
    // 视口左下角的 XYZ 轴向指示器：世界轴随相机旋转投影，用于辨认当前朝向。
    void drawAxisIndicator();

    void drawTerrainSection(int& id);
    void drawRegionSection(int& id);
    void drawObjectSection(int& id);
    void drawLightSection(int& id);

    void drawBrushRing();
    void drawLightGizmos();
    void drawSelectionGizmo();

    // 物体变换工具（拖动 / 旋转 / 缩放三轴 gizmo）
    void drawTransformGizmo();
    int pickGizmoAxis(int canvas_x, int canvas_y) const;
    void beginGizmoDrag(int axis, int canvas_x, int canvas_y);
    void updateGizmoDrag(int canvas_x, int canvas_y);
    bool projectToCanvas(const core::Vec3& world, float* out_x, float* out_y) const;
    float gizmoLength(const core::Vec3& center) const;
    bool axisParameter(const core::Vec3& center, int axis, int canvas_x, int canvas_y, float* out_t) const;
    bool ringAngle(const core::Vec3& center, int axis, int canvas_x, int canvas_y, float* out_angle) const;

    void applyTerrainStroke();
    void applyRegionStroke();
    void handleObjectTool();
    void handleLightTool();

    bool pickObject(int canvas_x, int canvas_y, int* out_object_id) const;
    bool pickLight(int canvas_x, int canvas_y, int* out_light_index) const;
    void pushUndo(Str label);
    void undo();
    void saveScene(const std::string& path);
    void loadScene(const std::string& path);
    void exportScreenshot(const std::string& path);
    void syncSunAngles();
    void applyLanguage();
    void syncLanguageFromUi();
    // 保证相机不会钻到地形以下：一旦视点低于地表就把焦点整体抬高。
    void clampCamera();
    // 把累积的鼠标像素增量按时间常数摊到多帧，消除「鼠标 125Hz / 画面 60Hz」造成的台阶感。
    void drainSmoothed(float dt, float* pending_x, float* pending_y, float* out_x, float* out_y);

    void setStatus(const std::string& message) { status_ = message; }

    AppOptions options_;
    core::Win32Window window_;
    core::FrameBuffer frame_;
    core::Rasterizer rasterizer_;
    core::OrbitCamera camera_;
    core::World world_;
    Ui ui_;
    core::UiRenderer ui_renderer_;
    int frames_drawn_ = 0;  // GPU 版 UI 渲染（不可用则退回 GDI 像素路径）
    core::InputState input_;

    Rect top_bar_;
    Rect left_panel_;
    Rect right_panel_;
    Rect bottom_bar_;
    Rect canvas_;

    ToolMode tool_ = ToolMode::Terrain;
    core::SculptMode sculpt_mode_ = core::SculptMode::Raise;
    float brush_radius_ = 24.0f;
    float brush_strength_ = 0.9f;
    int active_region_id_ = 1;
    core::PrimitiveKind place_kind_ = core::PrimitiveKind::Cube;
    bool place_enabled_ = false;  // 未选择待放置类型时为 false，避免误放
    float place_size_ = 6.0f;
    bool show_regions_ = true;
    bool show_light_gizmos_ = true;
    bool show_contours_ = true;
    bool show_antialias_ = true;
    float render_ms_ = 0.0f;         // 纯渲染耗时（不含 vsync 等待），用于区分「上屏帧率」与「渲染帧率」
    float region_band_width_ = 0.0f;  // 当前行政区着色带宽度（状态栏显示，便于核对判据）

    float sun_azimuth_ = 0.0f;
    float sun_elevation_ = 45.0f;

    bool hover_valid_ = false;
    core::Vec3 hover_point_ = core::Vec3(0.0f);
    bool stroke_active_ = false;
    float flatten_target_ = 0.0f;
    int selected_object_id_ = 0;
    int selected_light_ = -1;
    bool dragging_object_ = false;

    TransformMode transform_mode_ = TransformMode::Move;
    int gizmo_axis_ = -1;       // 悬停到的轴（-1 表示没有）
    int gizmo_drag_axis_ = -1;  // 正在拖动的轴
    bool gizmo_drag_undo_ = false;
    core::Vec3 gizmo_start_pos_ = core::Vec3(0.0f);
    core::Vec3 gizmo_start_scale_ = core::Vec3(1.0f);
    core::Vec3 gizmo_start_rot_ = core::Vec3(0.0f);
    float gizmo_start_t_ = 0.0f;
    float gizmo_start_angle_ = 0.0f;
    // 光源拖动：按下只「抓取」，指针移动超过阈值才真正拖动，
    // 并且保持按下时的相对偏移，避免一按就把灯吸到光标正下方。
    bool dragging_light_ = false;
    bool light_drag_active_ = false;
    bool light_drag_undo_ = false;
    float light_drag_accum_ = 0.0f;
    core::Vec3 light_drag_offset_ = core::Vec3(0.0f, 12.0f, 0.0f);
    core::Vec3 drag_start_object_pos_ = core::Vec3(0.0f);
    core::Vec3 drag_start_hit_ = core::Vec3(0.0f);
    bool orbiting_ = false;
    bool panning_ = false;
    float orbit_pending_x_ = 0.0f;
    float orbit_pending_y_ = 0.0f;
    float pan_pending_x_ = 0.0f;
    float pan_pending_y_ = 0.0f;

    std::string status_;
    int lang_index_ = 0;  // 语言下拉框的选中项（0 中文 / 1 English）
    float fps_ = 0.0f;
    float fps_accum_ = 0.0f;
    int fps_frames_ = 0;
    float last_frame_ms_ = 0.0f;

    std::vector<Snapshot> undo_stack_;

    // 基准模式（--bench）下记录的分阶段耗时
    std::vector<float> bench_ms_render_;
    std::vector<float> bench_ms_ui_;
    std::vector<float> bench_ms_present_;
};

}  // namespace editor
}  // namespace cec

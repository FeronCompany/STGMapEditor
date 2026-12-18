#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "render/Camera.h"
#include "render/SceneRenderer.h"
#include "platform/Window.h"
#include "scene/Project.h"
#include "scene/World.h"
#include "script/MapScript.h"

#include "app/KeyBindings.h"
#include "editor/EditorCamera.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"
#include "ui/Ui.h"
#include "ui/UiNode.h"
#include "ui/UiRenderer.h"

namespace cec {
namespace editor {

class TerrainSectionPanel;
class RegionSectionPanel;
class ObjectSectionPanel;
class LightSectionPanel;
class RightPanelPanel;
class TopBarPanel;
class BottomBarPanel;
class CanvasOverlayPanel;
class LeftDockPanel;
class ConfirmDialogPanel;
class ErrorDialogPanel;
class AboutDialogPanel;
class SettingsDialogPanel;
class ProjectDialogPanel;

enum class ToolMode { Terrain = 0, Region, Object };
enum class TransformMode { Move = 0, Rotate, Scale };
enum class ObjectCategory { Basic = 0, Light, Custom };

struct AppOptions {
    std::string screenshot_path;  // when set the editor renders one frame, dumps a PNG and exits
    int width = 1440;
    int height = 860;
    int seed = 20261213;
    int tool = 2;  // 0 terrain / 1 region / 2 object（光源并入物体面板）；默认打开物体
    bool tool_explicit = false;
    bool width_explicit = false;
    bool height_explicit = false;
    Lang lang = "zh";
    bool lang_explicit = false;  // 命令行显式指定语言时不跟随系统
    float bench_seconds = 0.0f;  // >0 时取消帧率限制，跑指定秒数后输出帧耗时统计并退出
    int antialias = -1;          // 未指定时使用本地偏好
    float target_fps = -1.0f;    // 0 不限帧，负值使用本地偏好
    bool ui_gdi = false;          // 强制用 GDI 画 UI（默认走 GPU）
    float camera_distance = 0.0f;  // >0 时覆盖初始相机距离（QA/截图用）
    float camera_target[3] = {0.0f, 0.0f, 0.0f};
    bool camera_target_set = false;
    float camera_pitch = -1.0f;  // >=0 时覆盖俯仰角（弧度）
    bool hidden = false;
};

class EditorApp {
    friend class TerrainSectionPanel;
    friend class RegionSectionPanel;
    friend class ObjectSectionPanel;
    friend class LightSectionPanel;
    friend class RightPanelPanel;
    friend class TopBarPanel;
    friend class BottomBarPanel;
    friend class CanvasOverlayPanel;
    friend class LeftDockPanel;
    friend class ConfirmDialogPanel;
    friend class ErrorDialogPanel;
    friend class AboutDialogPanel;
    friend class SettingsDialogPanel;
    friend class ProjectDialogPanel;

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
        std::vector<std::shared_ptr<core::Actor>> actors;
        std::vector<core::Light> lights;
        core::DirectionalLight sun;
        core::SkyEffect sky;
        Str label = Str::UndoSculpt;
    };

    enum class ConfirmAction { None, DeleteMap };
    enum class RunMode { None = 0, Test, Play };

    struct ScreenLogEntry {
        core::LogLevel level = core::LogLevel::Info;
        std::string text;
        float remaining = 0.0f;
    };

    struct UserSettings {
        bool loaded = false;
        bool maximized = false;
        int window_width = 0;
        int window_height = 0;
        bool has_tool = false;
        int tool = 2;
        int object_category = 0;
        bool has_lang = false;
        std::string lang = "zh";
        bool show_regions = true;
        bool show_contours = true;
        bool show_light_gizmos = true;
        bool overview_expanded = true;
        bool dock_terrain = true;
        bool dock_region = true;
        bool dock_object = true;
        int left_panel_width = 272;
        bool right_panel_collapsed = false;
        std::string theme_id = "dark";
        std::string last_project;
        std::string last_map;
        bool has_camera = false;
        float camera_x = 0.0f;
        float camera_y = 20.0f;
        float camera_z = 0.0f;
        float camera_distance = 305.0f;
        float camera_yaw = -2.35f;
        float camera_pitch = 0.34f;
        float camera_speed = 1.0f;
        float screen_log_lifetime = 3.0f;
        core::Vec3 screen_log_colors[4] = {
            core::Vec3(146.0f / 255.0f, 166.0f / 255.0f, 190.0f / 255.0f),
            core::Vec3(112.0f / 255.0f, 214.0f / 255.0f, 255.0f / 255.0f),
            core::Vec3(255.0f / 255.0f, 204.0f / 255.0f, 102.0f / 255.0f),
            core::Vec3(255.0f / 255.0f, 104.0f / 255.0f, 104.0f / 255.0f),
        };
    };

    void layout();
    void buildUiTree();
    void handleInput();
    void renderScene();
    void drawTerrainGrid();
    void drawSceneOverlay();
    void exportRenderStats();
    void drawUi();
    void openDockPanel(ToolMode mode);
    void closeDockPanel(ToolMode mode);
    void normalizeDockPanels();
    static const char* toolLabel(ToolMode tool);
    void deleteSelectedObject();
    void deleteSelectedLight();
    void deleteSun();
    void deleteSky();
    void requestDeleteMap();
    void confirmPendingDelete();
    void cancelPendingDelete();
    void openAboutDialog();
    void openSettings();
    // 项目文件对话框（自绘，风格与应用一致）。
    enum class ProjectDialogMode { None, Save, Load };
    void openProjectDialog(ProjectDialogMode mode);
    void refreshProjectDialog();
    void confirmProjectDialog();
    void showErrorDialog(const std::string& path);
    // 绘制视口左下角的 XYZ 轴向指示器。
    void drawAxisIndicator();

    void drawBrushRing();
    void drawPlacementGhost();
    core::Vec3 lightPlacementPosition() const;
    void drawLightGizmos();
    void drawSelectionGizmo();

    // 物体 / 光源变换工具（拖动 / 旋转 / 缩放三轴 gizmo）
    bool selectedTransformCenter(core::Vec3* out_center, bool* out_is_light) const;
    bool selectedTransformEditable(core::Vec3** out_pos, core::Vec3** out_rot, core::Vec3** out_scale,
                                   bool* out_is_light);
    // 太阳方向旋转线：仅保留纬度（南北向）环（0~180°，模拟纬度倾斜）。
    core::Vec3 sunOrbitCenter() const;
    core::Vec3 sunToSunDir() const;
    core::Vec3 sunUpTiltDir(float north_south_deg) const;
    core::Vec3 sunDirectionFromAngles(float north_south_deg, float elevation_deg) const;
    void sunAnglesFromDirection(const core::Vec3& direction, float* out_north_south, float* out_elevation) const;
    core::Vec3 sunIconCenter() const;
    // 天空（云朵）图标：地图上的云朵状图标，点击选中后展示天空/云层参数面板。
    core::Vec3 skyIconCenter() const;
    float skyIconWorldSize() const;
    bool skyIconScreen(float* out_cx, float* out_cy, float* out_radius) const;
    bool hitSkyIcon(int canvas_x, int canvas_y) const;
    void drawSkyIcon();
    core::Vec3 sunDirectionHandleWorld() const;
    core::Vec3 sunNorthSouthKnobWorld() const;
    float sunDirectionHandleLength() const;
    bool sunDirectionHandleScreen(float* out_hx, float* out_hy) const;
    bool sunRingAngleAt(int ring, int canvas_x, int canvas_y, float* out_angle) const;
    bool hitSunRing(int canvas_x, int canvas_y, int* out_ring) const;
    void beginSunRingDrag(int ring, int canvas_x, int canvas_y);
    void updateSunRingDrag(int canvas_x, int canvas_y);
    void drawSunDirectionRings();
    // 方向柄激活时返回可编辑方向的光源，否则返回 nullptr。
    core::Light* selectedDirectionLight();
    void drawTransformGizmo();
    int pickGizmoAxis(int canvas_x, int canvas_y) const;
    void beginGizmoDrag(int axis, int canvas_x, int canvas_y);
    void updateGizmoDrag(int canvas_x, int canvas_y);
    bool projectToCanvas(const core::Vec3& world, float* out_x, float* out_y) const;
    // 获取选中光源范围球手柄的屏幕位置与像素-世界比例。
    bool lightRangeHandleScreen(float* out_cx, float* out_cy, float* out_hx, float* out_hy, float* out_ppm) const;
    // 获取选中圆锥/定向光源方向柄的屏幕位置与世界长度。
    bool lightDirectionHandleScreen(float* out_hx, float* out_hy) const;
    float lightDirectionHandleLength(const core::Vec3& position) const;
    float gizmoLength(const core::Vec3& center) const;
    bool axisParameter(const core::Vec3& center, int axis, int canvas_x, int canvas_y, float* out_t) const;
    bool planeHitPoint(const core::Vec3& center, int axis_a, int axis_b, int canvas_x, int canvas_y,
                       core::Vec3* out_hit) const;
    bool ringAngle(const core::Vec3& center, int axis, int canvas_x, int canvas_y, float* out_angle) const;

    void applyTerrainStroke();
    void applyRegionStroke();
    void handleObjectTool();

    bool pickObject(int canvas_x, int canvas_y, int* out_object_id) const;
    int pickHoverObject(int canvas_x, int canvas_y) const;
    bool pickLight(int canvas_x, int canvas_y, int* out_light_index) const;
    void loadSettings();
    void saveSettings() const;
    void pushUndo(Str label);
    void pushUndoWithSun(Str label, const core::DirectionalLight& sun);
    void pollSunUndo();
    void pushUndoWithSky(Str label, const core::SkyEffect& sky);
    void pollSkyUndo();
    void undo();
    void initDefaultProject();
    void refreshMapLabels();
    void syncActiveMap();
    bool loadMapIntoWorld(int index);
    int startTestSession();
    int startPlaySession();
    void togglePauseSession();
    void endRunSession();
    void updatePlayWindow();
    void updateScreenLogs(float dt);
    int nativeMoveActorSimple(core::ScriptCallContext& context);
    core::Rgba screenLogColor(core::LogLevel level) const;
    void resetDebugSettings();
    void renderPlayScene();
    void startSessionMapScript();
    void restoreSessionSnapshot();
    void switchMap(int index);
    void createNewMap();
    void deleteActiveMap();
    void renameActiveMap(const std::string& name);
    void resetAfterWorldLoaded();
    void saveProject();
    void saveProjectWithDialog();
    void loadProjectWithDialog();
    void newProject();
    bool saveProjectToFile(const std::string& path);
    bool saveProjectAsName(const std::string& parent_dir, const std::string& name);
    bool loadProjectFromFile(const std::string& path, const std::string& preferred_map = std::string());
    void exportScreenshot(const std::string& path);
    void syncSunAngles();
    // 由纬度/经度/时间计算太阳方向并同步轨道角；以及从当前方向反推纬度/时间。
    void applySolarDirection();
    void syncSolarFromDirection();
    void applyLanguage();
    void syncLanguageFromUi();
    // 平滑消耗累积的拖拽增量，输出本帧位移。
    void drainSmoothed(float dt, float* pending_x, float* pending_y, float* out_x, float* out_y);

    void setStatus(const std::string& message) {
        status_ = message;
        status_ttl_ = 0.0f;
    }
    void setStatusTransient(const std::string& message, float seconds = 3.0f) {
        status_ = message;
        status_ttl_ = seconds;
    }

    AppOptions options_;
    core::Win32Window window_;
    core::FrameBuffer frame_;
    core::Rasterizer rasterizer_;
    EditorCamera camera_;
    float camera_move_speed_ = 1.0f;  // 编辑器相机移动速度倍率（视口上方滑条调节）
    Rect camera_speed_rect_;          // 相机速度滑条在窗口中的区域（避免画布工具抢输入）
    core::World world_;
    Ui ui_;
    core::UiRenderer ui_renderer_;
    int frames_drawn_ = 0;  // GPU 版 UI 渲染（不可用则退回 GDI 像素路径）
    core::InputState input_;

    // 由 UiNode 树组织的界面分层：背景区、浮层、模态层（各对话框为子节点）。
    std::unique_ptr<core::UiNode> ui_background_;
    std::unique_ptr<core::UiNode> ui_popups_;
    std::unique_ptr<core::UiNode> ui_modal_;
    core::UiNode* modal_confirm_ = nullptr;
    core::UiNode* modal_error_ = nullptr;
    core::UiNode* modal_project_ = nullptr;
    core::UiNode* modal_settings_ = nullptr;
    core::UiNode* modal_about_ = nullptr;
    std::unique_ptr<core::UiNode> terrain_panel_;
    std::unique_ptr<core::UiNode> region_panel_;
    std::unique_ptr<core::UiNode> object_panel_;

    Rect top_bar_;
    Rect left_panel_;
    Rect right_panel_;
    Rect bottom_bar_;
    Rect canvas_;

    ToolMode tool_ = ToolMode::Object;
    ObjectCategory object_category_ = ObjectCategory::Basic;
    bool dock_open_[3] = {true, true, true};  // 下标对应 ToolMode：地形 / 行政区 / 物体
    int docker_content_y_ = 0;
    int left_panel_width_ = 272;  // 左侧 docker 面板宽度，最小 272，最大窗口一半
    bool resizing_left_panel_ = false;
    bool left_panel_resize_hover_ = false;
    bool right_panel_collapsed_ = false;
    const char* window_menu_items_[3] = {nullptr, nullptr, nullptr};
    bool window_menu_checked_[3] = {false, false, false};
    const char* file_menu_items_[4] = {nullptr, nullptr, nullptr, nullptr};
    UserSettings settings_;
    bool interactive_mode_ = false;
    bool window_maximized_ = false;
    int window_normal_width_ = 1440;
    int window_normal_height_ = 860;
    core::SculptMode sculpt_mode_ = core::SculptMode::Raise;
    float brush_radius_ = 24.0f;
    float brush_strength_ = 0.9f;
    int active_region_id_ = 1;
    core::PrimitiveKind place_kind_ = core::PrimitiveKind::Cube;
    bool place_enabled_ = false;  // 未选择待放置类型时为 false，避免误放
    core::LightType place_light_type_ = core::LightType::Point;  // 待放置的光源类型
    float place_size_ = 6.0f;
    float place_rotation_y_ = 0.0f;  // 放置虚影的水平朝向（弧度）
    bool show_regions_ = true;
    bool show_light_gizmos_ = true;
    bool scene_overview_expanded_ = true;
    bool show_contours_ = true;
    core::GraphicsSettings graphics_;
    core::GraphicsSettings effectiveGraphics() const;
    void setAntialiasEnabled(bool enabled);
    std::string pending_screenshot_;
    int render_mode_ = 0;
    int effect_view_ = 0;
    bool show_render_stats_ = false;
    core::SceneRenderResult render_result_;
    core::SceneRenderResult play_render_result_;
    float render_ms_ = 0.0f;         // 纯渲染耗时（不含 vsync 等待），用于区分「上屏帧率」与「渲染帧率」
    float region_band_width_ = 0.0f;  // 当前行政区着色带宽度（状态栏显示，便于核对判据）

    float sun_north_south_ = 90.0f;  // 南北向角 0~180°：太阳运行轨道的南北倾斜
    float sun_elevation_ = 45.0f;    // 高度角 -5~185°：沿东升西落弧线的位置
    float sun_latitude_ = 40.0f;     // 纬度（北纬为正）
    float sun_longitude_ = 0.0f;     // 经度（东经为正，用于把 UTC 时间换算为地方太阳时）
    float sun_time_ = 12.0f;         // 太阳时间（UTC 小时，0~24）
    core::DirectionalLight sun_last_state_;
    bool sun_change_active_ = false;
    core::SkyEffect sky_last_state_;
    bool sky_change_active_ = false;

    bool hover_valid_ = false;
    core::Vec3 hover_point_ = core::Vec3(0.0f);
    int hover_region_id_ = 0;
    int hover_object_id_ = 0;
    bool stroke_active_ = false;
    float flatten_target_ = 0.0f;
    int selected_object_id_ = 0;
    int selected_light_ = -1;
    bool sun_selected_ = false;  // 是否选中了太阳（选中后才展示太阳参数面板）
    bool sky_selected_ = false;  // 是否选中了天空效果（选中后才展示云层参数面板）
    bool sky_icon_hover_ = false;  // 鼠标是否悬停在云朵图标上
    bool dragging_object_ = false;

    TransformMode transform_mode_ = TransformMode::Move;
    int gizmo_axis_ = -1;       // 悬停到的轴（-1 表示没有）
    int gizmo_drag_axis_ = -1;  // 正在拖动的轴
    bool gizmo_drag_undo_ = false;
    core::Vec3 gizmo_start_pos_ = core::Vec3(0.0f);
    core::Vec3 gizmo_start_scale_ = core::Vec3(1.0f);
    core::Vec3 gizmo_start_rot_ = core::Vec3(0.0f);
    core::Vec3 gizmo_start_plane_hit_ = core::Vec3(0.0f);
    float gizmo_start_t_ = 0.0f;
    float gizmo_start_angle_ = 0.0f;
    // 光源拖动：按下只「抓取」，指针移动超过阈值才真正拖动，
    // 并且保持按下时的相对偏移，避免一按就把灯吸到光标正下方。
    bool dragging_light_ = false;
    bool light_drag_active_ = false;
    bool light_drag_undo_ = false;
    float light_drag_accum_ = 0.0f;
    core::Vec3 light_drag_offset_ = core::Vec3(0.0f, 12.0f, 0.0f);
    bool dragging_light_radius_ = false;
    bool light_radius_undo_ = false;
    bool light_axes_hidden_ = false;  // 方向编辑模式时隐藏本体 XYZ 轴，重新点击灯泡后恢复
    bool gizmo_drag_direction_ = false;  // 正在拖动的 XYZ 轴属于方向柄而非物体本体
    bool sun_direction_active_ = false;  // 太阳方向编辑模式：拖动纬度（南北向）旋转线调整太阳方向
    int sun_drag_ring_ = -1;   // 正在拖动的旋转线：1=纬度（南北向）环
    int sun_hover_ring_ = -1;  // 悬停高亮的旋转线
    float sun_drag_start_ns_ = 90.0f;  // 拖拽起始南北向角（度）
    float sun_drag_start_el_ = 0.0f;   // 拖拽起始高度角（度）
    float sun_drag_start_angle_ = 0.0f;  // 拖拽起始射线在旋转线平面上的角度（弧度）
    bool sun_drag_angle_valid_ = false;  // 起始角度是否有效（鼠标射线与环平面不相交时兜底）
    core::Vec3 drag_start_object_pos_ = core::Vec3(0.0f);
    core::Vec3 drag_start_hit_ = core::Vec3(0.0f);
    bool orbiting_ = false;
    bool suppress_right_orbit_ = false;  // 右键结束放置时吞掉本次右键，避免顺带转动视角
    bool panning_ = false;
    float orbit_pending_x_ = 0.0f;
    float orbit_pending_y_ = 0.0f;
    float pan_pending_x_ = 0.0f;
    float pan_pending_y_ = 0.0f;

    core::Project project_;
    core::MapScript session_script_;
    std::string project_path_;
    RunMode run_mode_ = RunMode::None;
    bool session_paused_ = false;
    std::string session_snapshot_;
    std::vector<ScreenLogEntry> screen_logs_;
    float screen_log_lifetime_ = 3.0f;
    core::Vec3 screen_log_colors_[4] = {
        core::Vec3(146.0f / 255.0f, 166.0f / 255.0f, 190.0f / 255.0f),
        core::Vec3(112.0f / 255.0f, 214.0f / 255.0f, 255.0f / 255.0f),
        core::Vec3(255.0f / 255.0f, 204.0f / 255.0f, 102.0f / 255.0f),
        core::Vec3(255.0f / 255.0f, 104.0f / 255.0f, 104.0f / 255.0f),
    };
    core::Win32Window play_window_;
    core::FrameBuffer play_frame_;
    core::Rasterizer play_rasterizer_;
    core::Ui play_ui_;
    core::UiRenderer play_ui_renderer_;
    core::InputState play_input_;
    EditorCamera play_camera_;
    std::vector<std::string> map_label_storage_;
    std::vector<const char*> map_label_ptrs_;
    int map_selector_index_ = 0;

    ConfirmAction confirm_action_ = ConfirmAction::None;
    std::string confirm_message_;
    bool about_open_ = false;
    bool settings_open_ = false;
    int capture_action_ = -1;  // 正在等待按键绑定的动作索引（-1 表示未捕获）
    int settings_page_ = 1;    // 设置面板当前页：0 常规，1 快捷键
    float settings_nav_scroll_ = 0.0f;
    float settings_shortcut_scroll_ = 0.0f;
    ShortcutBindings shortcuts_;

    ProjectDialogMode project_dialog_mode_ = ProjectDialogMode::None;
    std::filesystem::path project_dialog_dir_;
    std::vector<std::pair<std::string, bool>> project_dialog_entries_;  // (名称, 是否是目录)
    int project_dialog_selected_ = -1;
    float project_dialog_scroll_ = 0.0f;
    std::string project_dialog_name_;
    std::string project_dialog_path_input_;
    bool error_dialog_open_ = false;
    std::string error_dialog_path_;

    std::string status_;
    float status_ttl_ = 0.0f;  // >0 表示临时提示，倒计时结束后恢复“就绪”
    int lang_index_ = 0;  // 语言下拉框的选中项（对应已加载语言索引）
    std::vector<const char*> lang_items_;  // 语言下拉框条目
    int theme_index_ = 0;  // 主题下拉框的选中项（对应 theme 模块中的主题索引）
    std::vector<const char*> theme_items_;  // 主题下拉框条目（保持稳定存储供浮层引用）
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

#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "concurrency/Timer.h"
#include "render/Camera.h"
#include "render/SceneRenderer.h"
#include "platform/Window.h"
#include "render/MaterialLibrary.h"
#include "scene/ActorClasses.h"
#include "scene/Project.h"
#include "scene/World.h"
#include "script/MapScript.h"

#include "app/KeyBindings.h"
#include "editor/EditorCamera.h"
#include "editor/ProjectModule.h"
#include "editor/TransformGizmo.h"
#include "i18n/I18n.h"
#include "ui/Theme.h"
#include "ui/Ui.h"
#include "ui/UiNode.h"
#include "ui/UiRenderer.h"
#include "workbench/Workbench.h"

namespace cec {
namespace editor {

class MainWorkbench;
class ClassEditorWorkbench;
class MaterialEditorWorkbench;
class MaterialBrowserPanel;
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
class CreateClassDialogPanel;

enum class ToolMode { Terrain = 0, Region, Object };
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
    bool class_editor = false;  // 启动后直接打开类编辑器工作台（QA/截图用）
    bool material_editor = false;  // 启动后直接打开材质编辑器工作台（QA/截图用）
    bool create_class_dialog = false;  // 启动后直接打开“创建自定义类”窗口（QA/截图用）
    std::string project_path;           // 启动后打开的项目文件（可选）
    bool packaged = false;              // 由打包项目目录启动（忽略用户编辑器偏好并自动打开随包项目）
    int object_category = -1;           // 0 基础物体 / 1 光源 / 2 自定义物体；-1 使用默认/设置
};

class EditorApp {
    friend class TerrainSectionPanel;
    friend class RegionSectionPanel;
    friend class ObjectSectionPanel;
    friend class ParamPanel;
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
    friend class CreateClassDialogPanel;
    friend class MainWorkbench;
    friend class ClassEditorWorkbench;
    friend class MaterialEditorWorkbench;
    friend class MaterialBrowserPanel;

public:
    int init(const AppOptions& options);
    int destroy();
    int run();
    // 打开类编辑器工作台，编辑当前选中 Actor 对应的类。
    void openClassEditorForSelectedActor();
    // 打开类编辑器工作台，编辑给定 Actor 对应的类（以其类型和组件层级为类模版）。
    void openClassEditorForActor(const core::Actor& actor);
    // 打开类编辑器工作台，编辑指定类型键对应的类（无需地图中存在该类实例）。
    void openClassEditorForClass(const std::string& type_key);
    // 请求删除指定类型键对应的自定义类（弹出确认提示框）。
    void requestDeleteClass(const std::string& type_key);
    // 打开材质编辑器工作台编辑指定材质（内置材质只读打开）。
    void openMaterialEditor(const std::string& material_id);
    // 在当前项目资源目录新建默认材质并打开材质编辑器。
    void createProjectMaterial();
    // 复制指定材质（内置或项目）为新的项目材质，返回新材质 id；失败返回空串。
    std::string duplicateMaterialToProject(const std::string& source_id);
    // 删除项目材质，并把引用该材质的材质槽回退到默认材质。
    void deleteProjectMaterial(const std::string& material_id);
    // 项目材质重命名后同步更新场景中引用旧 id 的材质槽。
    void renameMaterialReferences(const std::string& old_id, const std::string& new_id);
    // 打开材质浏览器停靠面板。
    void openMaterialBrowser();
    // 当前项目材质资源目录（无项目时返回空）。
    std::string materialResourceDir() const;
    std::string editing_material_id() const;
    // 从其它工作台返回主工作台。
    void returnToMainWorkbench();
    // 切换到上一个工作台（历史最多保存一条，可在两个工作台之间切换）。
    void switchToPreviousWorkbench();
    // 重新加载项目 C++ 动态库、脚本类与类覆盖文件（外部修改后使用）。
    void reloadProjectResources();
    // 打开“创建自定义类”模态窗口。
    void openCreateClassDialog();
    // 将当前项目打包为独立可执行项目目录（可执行文件、DLL 与项目资源）。
    void packageProject();

private:
    struct Rect {
        int x = 0, y = 0, w = 0, h = 0;
        bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    };

    enum class SnapshotKind { World, ClassEditor };

    struct Snapshot {
        std::vector<float> heights;
        std::vector<int> cells;
        std::vector<std::shared_ptr<core::Actor>> actors;
        std::vector<core::Light> lights;
        core::DirectionalLight sun;
        core::SkyEffect sky;
        Str label = Str::UndoSculpt;
        SnapshotKind kind = SnapshotKind::World;
        // 类编辑器操作快照：保存类模板、继承组件下标与选中组件下标。
        bool has_class_editor = false;
        std::string class_editor_type_key;
        std::string class_editor_class_name;
        core::ActorClassSource class_editor_source = core::ActorClassSource::Custom;
        bool class_editor_read_only = false;
        std::string class_editor_base_display;
        std::shared_ptr<core::Actor> class_editor_template;
        std::vector<int> class_editor_inherited_indices;
        int class_editor_selected_index = -1;
        unsigned long long class_editor_gesture = 0;
    };
    static constexpr size_t kUndoHistoryLimit = 20;

    enum class ConfirmAction { None, DeleteMap, DeleteClass };
    enum class RunMode { None = 0, Test, Play };

    struct ScreenLogEntry {
        core::LogLevel level = core::LogLevel::Info;
        std::string text;
        core::TimerId timer_id = 0;
    };

    struct UserSettings {
        bool loaded = false;
        bool maximized = false;
        int window_width = 0;
        int window_height = 0;
        bool has_tool = false;
        int tool = 2;
        int object_category = 0;
        bool primitives_geometry_expanded = true;
        bool primitives_physics_expanded = true;
        bool has_lang = false;
        std::string lang = "zh";
        bool show_regions = true;
        bool show_contours = true;
        bool show_light_gizmos = true;
        bool show_colliders = false;
        bool show_object_outlines = false;
        bool param_panel_open = true;
        float material_editor_graph_ratio = 0.66f;
        bool overview_expanded = true;
        bool dock_terrain = true;
        bool dock_region = true;
        bool dock_object = true;
        bool dock_material_browser = true;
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
        float class_editor_camera_speed = 1.0f;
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
    void switchWorkbench(WorkbenchKind kind);
    void handleInput();
    void renderScene();
    void drawTerrainGrid();
    void drawSceneOverlay();
    void exportRenderStats();
    void drawUi();
    void openDockPanel(ToolMode mode);
    void openParamPanel();
    void closeDockPanel(ToolMode mode);
    void closeDockPanelAt(int index);
    void normalizeDockPanels();
    static const char* toolLabel(ToolMode tool);
    void deleteSelectedObject();
    void deleteSelectedLight();
    void deleteSun();
    void deleteSky();
    void requestDeleteMap();
    // 收集继承指定类的所有后代类类型键（不含目标类自身）。
    std::vector<std::string> collectClassSubclasses(const std::string& type_key) const;
    // 删除给定类型键的类文件并刷新项目资源（用于普通删除与递归清理子类）。
    void deleteClassesByTypeKeys(const std::vector<std::string>& type_keys);
    void confirmPendingDelete();
    void cancelPendingDelete();
    void openAboutDialog();
    void openSettings();
    // 当前项目坐标轴模式（决定编辑器显示/输入坐标的约定）。
    core::AxisMode axisMode() const { return project_.axisMode(); }
    // 切换当前项目的坐标轴模式，并写入项目文件。
    void setAxisModeIndex(int index);
    // 设置项目默认启动场景（地图名），并写入项目文件。
    void setDefaultMapIndex(int index);
    // 项目文件对话框（自绘，风格与应用一致）。
    enum class ProjectDialogMode { None, Save, Load };
    void openProjectDialog(ProjectDialogMode mode);
    void refreshProjectDialog();
    void confirmProjectDialog();
    void showErrorDialog(const std::string& path, const std::string& reason = std::string());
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
    // 类编辑器操作入栈：同时记录当前世界与类模板快照，操作记忆在所有工作台共享。
    void pushClassEditorUndo(Str label);
    void pushUndoWithSun(Str label, const core::DirectionalLight& sun);
    void pollSunUndo();
    void pushUndoWithSky(Str label, const core::SkyEffect& sky);
    void pollSkyUndo();
    Snapshot captureHistorySnapshot(Str label, SnapshotKind kind) const;
    bool restoreHistorySnapshot(const Snapshot& snapshot);
    void undo();
    void redo();
    void initDefaultProject();
    void refreshMapLabels();
    void syncActiveMap();
    bool loadMapIntoWorld(int index);
    int startTestSession();
    int startPlaySession();
    void togglePauseSession();
    void endRunSession();
    void updatePlayWindow();
    void clearScreenLogs();
    void cancelStatusTimer();
    int nativeMoveActorSimple(core::ScriptCallContext& context);
    int nativeApplyImpulse(core::ScriptCallContext& context);
    int nativeApplyImpulseWithDirection(core::ScriptCallContext& context);
    core::Rgba screenLogColor(core::LogLevel level) const;
    void resetDebugSettings();
    void renderPlayScene();
    void startSessionMapScript();
    void restoreSessionSnapshot();
    // 会话级脚本类实例绑定与生命周期：为场景中脚本类 Actor 创建实例并调用 init/onGameStart/destroy。
    struct SessionScriptActor {
        core::Actor* actor = nullptr;
        core::ScriptValue instance;
    };
    void bindSessionScriptActors();
    void callSessionActorHook(const char* hook_name);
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
    // 加载项目相关的动态库与脚本类（不触发布局重建）。
    void loadProjectResourcesFor(const std::filesystem::path& project_dir, const core::Project& project,
                                 std::string* out_error);
    // 按类类型键创建实例，并应用项目 data/classes/<type_key>.pdclass 中的类默认参数覆盖。
    std::shared_ptr<core::Actor> createActorForClass(const std::string& type_key);
    // 将类模板的默认参数与自有组件同步到所有地图中该类的已放置实例（保留实例位置/朝向/名称/ID）。
    void applyClassTemplateToInstances(const std::string& type_key, const core::Actor& class_template,
                                       bool apply_defaults = true);
    // 按 data/classes 下的 .pdclass 把类覆盖数据同步到当前工程所有地图实例（读档/重载后调用）。
    void syncProjectClassOverridesToInstances(const std::filesystem::path& project_dir, bool apply_defaults);
    // legacy_actor_mapping=false 时 "actor" 使用内核注册表的空 Actor 工厂（取父类模板时使用）。
    std::shared_ptr<core::Actor> createActorForClassImpl(const std::string& type_key, bool legacy_actor_mapping);
    void exportScreenshot(const std::string& path);
    void syncSunAngles();
    // 由纬度/经度/时间计算太阳方向并同步轨道角；以及从当前方向反推纬度/时间。
    void applySolarDirection();
    void syncSolarFromDirection();
    void applyLanguage();
    void syncLanguageFromUi();
    // 平滑消耗累积的拖拽增量，输出本帧位移。
    void drainSmoothed(float dt, float* pending_x, float* pending_y, float* out_x, float* out_y);

    void setStatus(const std::string& message);
    void setStatusTransient(const std::string& message, float seconds = 3.0f);

    AppOptions options_;
    core::Win32Window window_;
    core::FrameBuffer frame_;
    core::Rasterizer rasterizer_;
    EditorCamera camera_;
    float camera_move_speed_ = 1.0f;  // 编辑器相机移动速度倍率（视口上方滑条调节）
    float class_editor_camera_speed_ = 1.0f;  // 类编辑器独立视口相机速度倍率（其视口上方滑条调节）
    Rect camera_speed_rect_;          // 相机速度滑条在窗口中的区域（避免画布工具抢输入）
    Rect viewport_menu_rect_;         // 视口显示下拉框在窗口中的区域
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
    core::UiNode* modal_create_class_ = nullptr;
    // 顶栏以下的可切换工作台：主工作台（地图编辑）与类编辑器工作台，二者均由 ui_background_ 持有。
    MainWorkbench* main_workbench_ = nullptr;
    ClassEditorWorkbench* class_editor_workbench_ = nullptr;
    MaterialEditorWorkbench* material_editor_workbench_ = nullptr;
    // 类默认参数/组件定义版本：类编辑器保存后递增，参数面板据此刷新“恢复类默认值”箭头比较基准。
    unsigned long long class_definition_revision_ = 0;
    core::MaterialLibrary materials_;
    void reloadMaterials();
    void syncMaterialReferences();
    WorkbenchKind active_workbench_ = WorkbenchKind::Main;
    WorkbenchKind previous_workbench_ = WorkbenchKind::Main;
    bool has_previous_workbench_ = false;

    Rect top_bar_;
    Rect left_panel_;
    Rect right_panel_;
    Rect bottom_bar_;
    Rect canvas_;

    ToolMode tool_ = ToolMode::Object;
    ObjectCategory object_category_ = ObjectCategory::Basic;
    // 基础物体分类折叠状态（持久化到用户设置）。
    bool basic_geometry_expanded_ = true;
    bool basic_physics_expanded_ = true;
    // 左侧停靠面板：下标 0 对象 / 1 地形 / 2 行政区 / 3 参数面板 / 4 材质浏览器。
    bool dock_open_[5] = {true, true, true, true, true};
    // 当前激活的左侧面板下标（0..4）；参数面板与材质浏览器与其它面板平级。
    int active_dock_panel_ = 2;
    int docker_content_y_ = 0;
    int left_panel_width_ = 272;  // 左侧 docker 面板宽度，最小 272，最大窗口一半
    bool resizing_left_panel_ = false;
    bool left_panel_resize_hover_ = false;
    bool right_panel_collapsed_ = false;
    int axis_mode_index_ = 1;  // 项目设置下拉框当前索引（与 project_.axisMode 同步，PD 编辑器默认 Z 向上）
    int default_map_index_ = 0;  // 项目设置“默认场景”下拉框当前索引
    const char* window_menu_items_[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    bool window_menu_checked_[5] = {false, false, false, false, false};
    const char* file_menu_items_[4] = {nullptr, nullptr, nullptr, nullptr};
    const char* edit_menu_items_[2] = {nullptr, nullptr};
    const char* package_menu_items_[2] = {nullptr, nullptr};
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
    bool place_collision_volume_ = false;  // 当前待放置项为“物理/碰撞体积”时为 true
    bool place_enabled_ = false;  // 未选择待放置类型时为 false，避免误放
    core::LightType place_light_type_ = core::LightType::Point;  // 待放置的光源类型
    std::string place_custom_class_key_;  // 待放置的自定义/项目/脚本类类型键；空表示普通图元/碰撞体积
    float place_size_ = 6.0f;
    float place_rotation_y_ = 0.0f;  // 放置虚影的水平朝向（弧度）
    bool show_regions_ = true;
    bool show_light_gizmos_ = true;
    bool scene_overview_expanded_ = true;
    bool show_contours_ = true;
    bool show_colliders_ = false;        // 视口显示：所有 Actor 的碰撞体线框
    bool show_object_outlines_ = false;  // 视口显示：物体轮廓线（包围框）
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
    TransformGizmoDragState gizmo_drag_state_;
    core::Vec3 gizmo_start_pos_ = core::Vec3(0.0f);
    core::Vec3 gizmo_start_scale_ = core::Vec3(1.0f);
    core::Vec3 gizmo_start_rot_ = core::Vec3(0.0f);
    // 光源拖动：按下只「抓取」，指针移动超过阈值才真正拖动，
    // 并且保持按下时的相对偏移，避免一按就把灯吸到光标正下方。
    bool dragging_light_ = false;
    // 直接拖动方向手柄旋转聚光/定向光方向。
    bool light_direction_drag_ = false;
    bool light_direction_drag_moved_ = false;
    bool light_direction_drag_undo_ = false;
    int light_direction_drag_x_ = 0;
    int light_direction_drag_y_ = 0;
    core::Vec3 light_direction_drag_start_ = core::Vec3(0.0f, -1.0f, 0.0f);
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
    std::vector<SessionScriptActor> session_script_actors_;
    ProjectModule project_module_;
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
    std::string pending_delete_class_key_;
    std::vector<std::string> pending_delete_class_subclasses_;
    bool pending_delete_recursive_ = false;
    bool about_open_ = false;
    bool settings_open_ = false;
    bool create_class_open_ = false;
    int capture_action_ = -1;  // 正在等待按键绑定的动作索引（-1 表示未捕获）
    int settings_page_ = 0;    // 设置面板当前页：0 常规，1 项目设置，2 快捷键，3 调试，4 画面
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
    std::string error_dialog_reason_;

    std::string status_;
    core::TimerId status_timer_id_ = 0;  // 临时状态提示的自动恢复定时任务
    int lang_index_ = 0;  // 语言下拉框的选中项（对应已加载语言索引）
    std::vector<const char*> lang_items_;  // 语言下拉框条目
    int theme_index_ = 0;  // 主题下拉框的选中项（对应 theme 模块中的主题索引）
    std::vector<const char*> theme_items_;  // 主题下拉框条目（保持稳定存储供浮层引用）
    float fps_ = 0.0f;
    float fps_accum_ = 0.0f;
    int fps_frames_ = 0;
    float last_frame_ms_ = 0.0f;

    std::vector<Snapshot> undo_stack_;
    std::vector<Snapshot> redo_stack_;
    unsigned long long class_undo_gesture_ = 0;

    // 基准模式（--bench）下记录的分阶段耗时
    std::vector<float> bench_ms_render_;
    std::vector<float> bench_ms_ui_;
    std::vector<float> bench_ms_present_;
};

}  // namespace editor
}  // namespace cec

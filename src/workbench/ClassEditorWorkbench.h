#pragma once

#include <memory>
#include <string>
#include <vector>

#include "editor/ActorClassRegistry.h"
#include "editor/TransformGizmo.h"
#include "i18n/I18n.h"
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/Rasterizer.h"
#include "scene/Actor.h"
#include "workbench/ViewportCameraController.h"
#include "workbench/Workbench.h"

namespace cec {
namespace core {
class Component;
class StaticMeshComponent;
class UiScrollView;
}  // namespace core
namespace editor {

struct EditorContext;
struct ClassEditorSnapshot;
class ClassEditorHeaderView;
class ClassEditorGraphView;
class ClassEditorBasicParamsView;
class ClassEditorComponentParamsView;
class ClassEditorViewportFrameView;
class ClassEditorContextMenuView;

// 类编辑器工作台：编辑类的默认参数与组件父子层级，并在独立视口中可视化类成员（网格体、碰撞体等）。
// 当前由 Actor 参数面板入口打开，以选中 Actor 的类型与组件层级作为类模版；
// 后续开放给脚本的其它类可以复用同一工作台，只需换用对应的类模版来源。
class ClassEditorWorkbench : public Workbench {
public:
    explicit ClassEditorWorkbench(EditorContext& ctx);
    ~ClassEditorWorkbench() override;

    WorkbenchKind kind() const override { return WorkbenchKind::ClassEditor; }
    const char* id() const override { return "class_editor"; }

    // 以给定 Actor 的类型和组件层级初始化类模版；成功返回 0。
    int openForActor(const core::Actor& actor);
    // 清理当前类模板（项目模块/脚本重载前调用）。
    void resetTemplate();
    // 记录/恢复类编辑器快照状态（供共享撤销栈使用）。
    bool captureClassEditorSnapshot(ClassEditorSnapshot* out) const;
    bool restoreClassEditorSnapshot(const ClassEditorSnapshot& snapshot);
    float classEditorCameraSpeed() const { return class_editor_camera_speed_; }
    void setClassEditorCameraSpeed(float speed) { class_editor_camera_speed_ = speed; }
    const std::string& className() const { return class_name_; }
    bool modified() const { return modified_; }
    // 将类模板与覆盖参数持久化到项目（无当前类模板时为空操作）。
    void persistData() { persistClassData(); }
    void onActivated() override;
    void onDeactivated() override;
    // 按窗口尺寸计算工作台内部区域：标题条、组件视图、基本参数面板、预览视口与组件参数面板。
    void layoutWorkbench(int width, int height) override;
    // 处理类编辑器输入：返回主工作台快捷键、预览视口相机的旋转/平移/缩放。
    void handleInput() override;
    // 渲染独立的白底灰网格平台视口，递归绘制类组件并拷贝到窗口表面。
    void renderViewport();
    // 在切换到本工作台前预先完成布局与预览渲染资源初始化。
    void prepare();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    friend class ClassEditorHeaderView;
    friend class ClassEditorGraphView;
    friend class ClassEditorBasicParamsView;
    friend class ClassEditorComponentParamsView;
    friend class ClassEditorViewportFrameView;
    friend class ClassEditorContextMenuView;

    struct RowHit {
        core::Component* component = nullptr;
        int x = 0;
        int y = 0;
        int w = 0;
        int h = 0;
    };

    void drawHeaderBar(core::Ui& ui, const WorkbenchRect& rect);
    void drawComponentGraph(core::Ui& ui, const WorkbenchRect& rect);
    void drawBasicParams(core::Ui& ui, const WorkbenchRect& rect);
    void drawBasicParamsContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h,
                                float scroll);
    void drawComponentParams(core::Ui& ui, const WorkbenchRect& rect);
    void drawComponentParamsContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w, int viewport_h,
                                    float scroll);
    void drawViewportFrame(core::Ui& ui, const WorkbenchRect& rect);
    void drawContextMenu(core::Ui& ui);
    // 将类编辑器中对自定义/项目/脚本类的可编辑修改写回项目 .pdclass。
    void persistClassData();
    // 在修改类模板前记录一步共享撤销快照（只读类不记录）。
    void pushUndo(Str label);
    // 只读组件参数面板绘制（内核/编辑器/项目 C++ 类组件或继承锁定的父类组件）。
    void drawLockedComponentParams(core::Ui& ui, const WorkbenchRect& rect);
    // 类权限判定：内核/编辑器/项目 C++ 类整体只读；脚本/自定义类可在类编辑器中编辑。
    bool classReadOnly() const;
    bool classDefaultsEditable() const;
    bool classCustom() const;
    bool isComponentLocked(const core::Component* component) const;
    const char* classSourceLabel() const;
    // 用父类默认实例匹配并记录当前类模板中继承自父类的组件。
    void collectInheritedComponents(const core::Actor& base_actor);
    // 递归绘制组件实体网格（网格体组件）与子组件。
    void drawComponentSolid(core::Component* component);
    // 绘制单个组件的局部包围盒线框；color/alpha/width_px 控制线框样式。
    void drawComponentWire(core::Component* component, const core::Vec3& color, float alpha, int width_px);
    // 递归绘制所有组件的线框并高亮当前选中组件。
    void drawComponentWires(core::Component* component);
    void drawPreviewOverlay();
    // 将类预览渲染到预览帧缓冲（不上屏）。
    void renderPreviewFrame();
    // 构造类预览渲染环境。
    core::ShadeEnv previewEnv(const core::Vec3& background) const;
    // 选中组件；再次选中同一组件时取消选中，并同步组件参数面板状态。
    void selectComponent(core::Component* component);
    // 把当前选中组件的参数同步到组件参数编辑控件。
    void syncComponentEditor();
    // 刷新网格体下拉框的本地化条目文本，保持下拉浮层打开期间的指针稳定。
    void refreshMeshItems();
    // 初始化独立视口使用的静态图元网格。
    void initPreviewMeshes();
    // 更新类模版包围盒、落地高度与平台尺寸；reset_camera 为 true 时同时重置预览相机视角。
    // ground_actor 为 true 时才按包围盒重新落位 Actor，否则保留 Actor 位置（新根基准不被重置）。
    void updatePreviewBounds(bool reset_camera, bool ground_actor = false);
    // 在 parent 下添加指定类型组件（0=网格体，1=碰撞体，2=音源）；parent 为空时作为根组件添加。
    void addComponentOfKind(int kind, core::Component* parent);
    // 判断组件是否仍属于当前类模版。
    bool componentInTemplate(core::Component* component) const;
    // 判断 node 是否为 ancestor 本身或其后代，用于阻止拖拽产生循环父子关系。
    bool isSameOrDescendant(core::Component* ancestor, core::Component* node) const;
    // 递归删除组件及其所有子组件，并修正选中态。
    void removeComponentSubtree(core::Component* component);
    // 调整组件父子关系并保持各组件世界变换；invert 仅对直系父子生效（子组件替代父组件位置），
    // 若旧父组件是根组件则新根成为 Actor 位置基准，其它组件相对变换同步重算。
    bool reparentComponentPreservingWorld(core::Component* source, core::Component* target, bool invert);
    // 以深度优先顺序收集类模版组件树，输出组件与深度。
    void collectComponentRows(std::vector<core::Component*>* components, std::vector<int>* depths) const;
    // 计算类模版所有组件的合并局部包围盒（已包含 Actor 缩放）。
    core::Aabb computeTemplateBounds() const;
    // 取静态网格体组件当前资源的局部包围盒；项目资源缺失时回退到内置图元包围盒。
    bool componentMeshBounds(const core::StaticMeshComponent& mesh, core::Aabb* out) const;

    // 当前选中组件是否允许在视口中变换（只读类/继承锁定组件除外）。
    bool canTransformSelectedComponent() const;
    // 是否为根组件（无父组件的顶层组件）；根组件禁止移动，仅允许旋转/缩放。
    bool isRootComponent(const core::Component* component) const;
    // Actor 与组件的局部/世界变换矩阵，用于预览绘制和拖动计算。
    core::Mat4 actorMatrix() const;
    core::Mat4 componentLocalMatrix(const core::Component* component) const;
    core::Mat4 componentWorldMatrix(const core::Component* component) const;
    // 当前选中组件在视口中的共用 TransformGizmo 坐标（世界三轴）。
    TransformGizmoFrame selectedComponentGizmoFrame() const;
    GizmoViewport gizmoViewport() const;
    // 开始并更新视口中的组件变换拖动（复用主工作台 TransformGizmo 手柄）。
    void beginComponentDrag(int handle);
    void updateComponentDrag(int mouse_x, int mouse_y);
    // 拾取当前选中组件变换手柄：-1 无，0/1/2 单轴，3/4/5 双轴平面/三角手柄。
    int pickComponentGizmoHandle(int mouse_x, int mouse_y) const;
    // 在预览视口中按鼠标位置拾取组件（射线与网格体/碰撞体包围盒求交）。
    core::Component* pickComponentAtViewport(int mouse_x, int mouse_y) const;
    // 为类编辑器新增组件生成不重复的命名（如 static_mesh_3）。
    std::string uniqueComponentName(const char* prefix) const;
    // 在预览视口中绘制选中组件的变换手柄。
    void drawComponentTransformGizmo();

    std::shared_ptr<core::Actor> template_actor_;
    float class_editor_camera_speed_ = 1.0f;
    core::FrameBuffer preview_frame_;
    core::Rasterizer preview_rasterizer_;
    core::OrbitCamera preview_camera_;
    ViewportCameraController viewport_camera_;
    const core::Mesh* preview_meshes_[7] = {};

    WorkbenchRect header_rect_;
    WorkbenchRect graph_rect_;
    WorkbenchRect basic_rect_;
    WorkbenchRect viewport_rect_;
    WorkbenchRect viewport_speed_rect_;
    WorkbenchRect component_rect_;

    std::string class_name_;
    std::string class_type_key_;
    std::string component_search_;
    ActorClassSource class_source_ = ActorClassSource::Custom;
    bool editor_read_only_ = false;
    bool modified_ = false;
    std::string base_class_display_;
    std::vector<const core::Component*> inherited_components_;
    core::Component* selected_component_ = nullptr;
    core::Component* scroll_component_ = nullptr;

    TransformMode component_transform_mode_ = TransformMode::Move;
    int component_gizmo_hover_ = -1;
    int component_drag_handle_ = -1;
    bool component_drag_active_ = false;
    bool component_drag_undo_recorded_ = false;
    TransformGizmoDragState component_gizmo_drag_;
    core::Mat4 component_drag_parent_inverse_linear_;
    core::Vec3 component_drag_start_offset_ = core::Vec3(0.0f);
    core::Vec3 component_drag_start_rotation_ = core::Vec3(0.0f);
    core::Vec3 component_drag_start_scale_ = core::Vec3(1.0f);
    WorkbenchRect component_mode_rects_[3];

    std::vector<RowHit> row_hits_;
    core::Component* drag_source_ = nullptr;
    bool drag_active_ = false;
    int drag_start_x_ = 0;
    int drag_start_y_ = 0;
    bool context_menu_open_ = false;
    bool context_submenu_open_ = false;
    bool context_root_ = false;
    core::Component* context_component_ = nullptr;
    int context_menu_x_ = 0;
    int context_menu_y_ = 0;

    float basic_scale_[3] = {1.0f, 1.0f, 1.0f};
    float collider_offset_[3] = {0.0f, 0.0f, 0.0f};
    float component_offset_[3] = {0.0f, 0.0f, 0.0f};
    float component_rotation_deg_[3] = {0.0f, 0.0f, 0.0f};
    float component_scale_[3] = {1.0f, 1.0f, 1.0f};
    int mesh_dropdown_index_ = 0;
    std::vector<std::string> mesh_items_storage_;
    std::vector<std::string> mesh_items_search_;
    std::vector<std::string> mesh_items_details_;
    std::vector<std::string> mesh_items_asset_paths_;
    std::string mesh_search_;
    int mesh_dropdown_synced_kind_ = -1;
    std::string mesh_dropdown_synced_asset_;
    unsigned long long mesh_dropdown_synced_revision_ = 0;
    unsigned long long mesh_items_revision_ = 0;
    std::string mesh_items_root_;
    std::vector<std::string> material_items_storage_;
    std::vector<std::string> material_items_ids_;
    std::vector<const char*> material_items_ptrs_;
    std::vector<int> material_dropdown_indices_;
    std::vector<std::string> material_synced_ids_;
    unsigned long long material_items_revision_ = 0;
    int sound_audio_index_ = -1;
    std::string sound_audio_synced_ref_;
    std::string sound_audio_search_;
    void refreshMaterialItems();
    int component_content_height_ = 0;
    int basic_content_height_ = 0;
    ClassEditorHeaderView* header_view_ = nullptr;
    ClassEditorGraphView* graph_view_ = nullptr;
    ClassEditorBasicParamsView* basic_view_ = nullptr;
    ClassEditorComponentParamsView* component_params_view_ = nullptr;
    ClassEditorViewportFrameView* viewport_frame_view_ = nullptr;
    ClassEditorContextMenuView* context_menu_view_ = nullptr;
    core::UiScrollView* basic_scroll_view_ = nullptr;
    core::UiScrollView* component_scroll_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec

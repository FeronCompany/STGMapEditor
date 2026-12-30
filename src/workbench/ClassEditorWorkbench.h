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
#include "workbench/ClassEditorSession.h"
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
    float classEditorCameraSpeed() const { return session_.class_editor_camera_speed_; }
    void setClassEditorCameraSpeed(float speed) { session_.class_editor_camera_speed_ = speed; }
    const std::string& className() const { return session_.class_name_; }
    std::string tabTitle() const override { return session_.class_name_; }
    bool modified() const override { return session_.modified_; }
    // 将类模板与覆盖参数持久化到项目（无当前类模板时为空操作）。
    void persistData() { persistClassData(); }
    void persist() override { persistData(); }
    void persistClassData() override;
    bool classReadOnly() const;
    const char* classSourceLabel() const;
    // 组件树与右键菜单使用的编辑操作。
    bool isComponentLocked(const core::Component* component) const;
    void addComponentOfKind(int kind, core::Component* parent);
    void collectComponentRows(std::vector<core::Component*>* components, std::vector<int>* depths) const;
    void syncComponentEditor();
    bool isSameOrDescendant(core::Component* ancestor, core::Component* node) const;
    void pushUndo(Str label);
    bool reparentComponentPreservingWorld(core::Component* source, core::Component* target, bool invert);
    void selectComponent(core::Component* component);
    bool componentInTemplate(core::Component* component) const;
    void removeComponentSubtree(core::Component* component);
    bool classDefaultsEditable() const;
    bool classCustom() const;
    void refreshMeshItems();
    void refreshMaterialItems();
    bool isRootComponent(const core::Component* component) const;
    void updatePreviewBounds(bool reset_camera, bool ground_actor = false);
    const core::OrbitCamera& previewCamera() const { return preview_camera_; }
    const WorkbenchRect& viewportSpeedRect() const { return viewport_speed_rect_; }
    void onActivated() override;
    void onDeactivated() override;
    // 按窗口尺寸计算工作台内部区域：标题条、组件视图、基本参数面板、预览视口与组件参数面板。
    void layoutWorkbench(int width, int height) override;
    // 处理类编辑器输入：返回主工作台快捷键、预览视口相机的旋转/平移/缩放。
    void handleInput() override;
    // 渲染独立的白底灰网格平台视口，递归绘制类组件并拷贝到窗口表面。
    bool renderViewport() override;
    // 在切换到本工作台前预先完成布局与预览渲染资源初始化。
    void prepare() override;

protected:
    void drawSelf(core::Ui& ui) override;

private:
    using RowHit = ClassEditorSession::RowHit;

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
    // 初始化独立视口使用的静态图元网格。
    void initPreviewMeshes();
    // 计算类模版所有组件的合并局部包围盒（已包含 Actor 缩放）。
    core::Aabb computeTemplateBounds() const;
    // 取静态网格体组件当前资源的局部包围盒；项目资源缺失时回退到内置图元包围盒。
    bool componentMeshBounds(const core::StaticMeshComponent& mesh, core::Aabb* out) const;

    // 当前选中组件是否允许在视口中变换（只读类/继承锁定组件除外）。
    bool canTransformSelectedComponent() const;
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

    ClassEditorSession session_;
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

    ClassEditorHeaderView* header_view_ = nullptr;
    ClassEditorGraphView* graph_view_ = nullptr;
    ClassEditorBasicParamsView* basic_view_ = nullptr;
    ClassEditorComponentParamsView* component_params_view_ = nullptr;
    ClassEditorViewportFrameView* viewport_frame_view_ = nullptr;
    ClassEditorContextMenuView* context_menu_view_ = nullptr;
};

}  // namespace editor
}  // namespace cec

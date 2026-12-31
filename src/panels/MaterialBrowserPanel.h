#pragma once

#include "editor/EditorViewContext.h"
#include "ui/UiNode.h"

namespace cec {
namespace editor {

struct EditorContext;
class AudioBrowserView;
class AnimationBrowserView;
class CustomNodeBrowserView;
class MaterialBrowserView;
class MaterialInstanceBrowserView;
class MeshBrowserView;
class SkeletalMeshBrowserView;
class TextureBrowserView;

// 内容浏览器面板：材质、材质实例、自定义材质节点、纹理、静态网格体、音频、骨骼网格体、骨骼动作八个标签页。
// 各页签列出的项目资产均可通过右键菜单删除；内置资产保持只读。
// 材质页签：内置只读材质与项目材质；左键点击进入材质编辑器，右键可复制/创建实例/删除项目材质。
// 材质实例页签：项目材质实例列表；左键进入实例材质编辑器，右键可删除。
// 自定义材质节点页签：查看已注册的自定义节点类，并通过脚本方式新建或删除项目节点脚本。
// 纹理浏览器页签：浏览已导入的 .pdtexture，左键进入纹理编辑器，右键可删除。
// 网格体浏览器页签：项目网格体与内置图元分两个独立、可折叠、可独立滚动的列表展示；
// 左键应用到当前选中对象的静态网格体组件，项目网格体右键可编辑或删除。
// 骨骼网格体页签：浏览 .pdskel，左键应用到当前对象（必要时转换组件类型），右键可删除。
// 骨骼动作页签：浏览 .pdanim，左键绑定到当前对象的骨骼网格体组件，右键可删除。
// 音频浏览器页签：项目音频与内置音频分两个独立、可折叠的列表展示；项目音频右键可播放、删除或打开音频编辑器。
class MaterialBrowserPanel : public core::UiNode {
public:
    explicit MaterialBrowserPanel(EditorContext& ctx);

protected:
    void drawSelf(core::Ui& ui) override;

private:
    void clearMenus();

    EditorContext& ctx_;
    EditorViewContext view_ctx_;
    TextureBrowserView* texture_view_ = nullptr;
    AudioBrowserView* audio_view_ = nullptr;
    MeshBrowserView* mesh_view_ = nullptr;
    SkeletalMeshBrowserView* skeletal_mesh_view_ = nullptr;
    AnimationBrowserView* animation_view_ = nullptr;
    MaterialBrowserView* material_view_ = nullptr;
    MaterialInstanceBrowserView* instance_view_ = nullptr;
    CustomNodeBrowserView* custom_node_view_ = nullptr;
    int active_tab_ = 0;  // 0=材质 1=材质实例 2=自定义节点 3=纹理 4=网格体 5=音频 6=骨骼网格体 7=骨骼动作
};

}  // namespace editor
}  // namespace cec

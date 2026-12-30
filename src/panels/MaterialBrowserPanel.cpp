#include "panels/MaterialBrowserPanel.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>

#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/MaterialService.h"
#include "editor/MeshService.h"
#include "editor/EditorHistory.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/DockState.h"
#include "editor/ProjectModule.h"
#include "editor/SelectionState.h"
#include "i18n/I18n.h"
#include "panels/AudioBrowserView.h"
#include "panels/AnimationBrowserView.h"
#include "panels/CustomNodeBrowserView.h"
#include "panels/MaterialBrowserView.h"
#include "panels/MaterialInstanceBrowserView.h"
#include "panels/MeshBrowserView.h"
#include "panels/SkeletalMeshBrowserView.h"
#include "panels/TextureBrowserView.h"
#include "render/Camera.h"
#include "render/MaterialLibrary.h"
#include "render/MaterialNodeClass.h"
#include "render/Mesh.h"
#include "render/TextureAsset.h"
#include "scene/Actor.h"
#include "scene/StaticMeshComponent.h"
#include "scene/SkeletalMeshComponent.h"
#include "script/ScriptInterpreter.h"
#include "ui/Theme.h"
#include "ui/UiScroll.h"

namespace cec {
namespace editor {

namespace detail_material_browser {
constexpr int kIdTabMaterials = 2140010;
constexpr int kIdTabInstances = 2140012;
constexpr int kIdTabNodes = 2140011;
constexpr int kIdTabTextures = 2140013;
constexpr int kIdTabMeshes = 2140014;
constexpr int kIdTabAudios = 2140015;
constexpr int kIdTabSkeletalMeshes = 2140016;
constexpr int kIdTabAnimations = 2140017;
}  // namespace detail_material_browser
using namespace detail_material_browser;

MaterialBrowserPanel::MaterialBrowserPanel(EditorContext& ctx) : ctx_(ctx) {
    material_view_ = static_cast<MaterialBrowserView*>(addChild(std::make_unique<MaterialBrowserView>(
        ctx_, [this](int tab) {
            active_tab_ = tab;
            clearMenus();
        })));
    instance_view_ = static_cast<MaterialInstanceBrowserView*>(
        addChild(std::make_unique<MaterialInstanceBrowserView>(ctx_)));
    texture_view_ = static_cast<TextureBrowserView*>(addChild(std::make_unique<TextureBrowserView>(ctx_)));
    audio_view_ = static_cast<AudioBrowserView*>(addChild(std::make_unique<AudioBrowserView>(ctx_)));
    mesh_view_ = static_cast<MeshBrowserView*>(addChild(std::make_unique<MeshBrowserView>(ctx_)));
    skeletal_mesh_view_ = static_cast<SkeletalMeshBrowserView*>(
        addChild(std::make_unique<SkeletalMeshBrowserView>(ctx_)));
    animation_view_ = static_cast<AnimationBrowserView*>(
        addChild(std::make_unique<AnimationBrowserView>(ctx_)));
    custom_node_view_ = static_cast<CustomNodeBrowserView*>(
        addChild(std::make_unique<CustomNodeBrowserView>(ctx_)));
}

void MaterialBrowserPanel::clearMenus() {
    if (material_view_) material_view_->clearMenu();
    if (instance_view_) instance_view_->clearMenu();
    if (texture_view_) texture_view_->clearMenu();
    if (audio_view_) audio_view_->clearMenu();
    if (mesh_view_) mesh_view_->clearMenu();
    if (skeletal_mesh_view_) skeletal_mesh_view_->clearMenu();
    if (animation_view_) animation_view_->clearMenu();
    if (custom_node_view_) custom_node_view_->clearMenu();
}

void MaterialBrowserPanel::drawSelf(core::Ui& ui) {
    const int cx = x();
    const int cw = width();
    int cy = y();

    ui.header(cx, cy, cw, pick("内容浏览器", "Content Browser"));
    cy += 22;

    const int tab_gap = 4;
    const int tab_w = (cw - tab_gap) / 2;
    const int material_tabs_y = cy;
    if (ui.button(kIdTabMaterials, cx, cy, tab_w, 24, pick("材质", "Materials"), active_tab_ == 0)) {
        active_tab_ = 0;
        clearMenus();
    }
    if (ui.button(kIdTabInstances, cx + tab_w + tab_gap, cy, cw - tab_w - tab_gap, 24,
                  pick("材质实例", "Instances"), active_tab_ == 1)) {
        active_tab_ = 1;
        clearMenus();
    }
    cy += 28;
    if (ui.button(kIdTabNodes, cx, cy, tab_w, 24, pick("自定义节点", "Custom Nodes"), active_tab_ == 2)) {
        active_tab_ = 2;
        clearMenus();
    }
    if (ui.button(kIdTabTextures, cx + tab_w + tab_gap, cy, cw - tab_w - tab_gap, 24,
                  pick("纹理浏览器", "Textures"), active_tab_ == 3)) {
        active_tab_ = 3;
        clearMenus();
    }
    ui.stroke(cx - 3, material_tabs_y - 3, cw + 6, 58, theme::palette().panel_border);
    cy += 30;
    if (ui.button(kIdTabMeshes, cx, cy, tab_w, 24, pick("网格体", "Meshes"), active_tab_ == 4)) {
        active_tab_ = 4;
        clearMenus();
    }
    if (ui.button(kIdTabAudios, cx + tab_w + tab_gap, cy, cw - tab_w - tab_gap, 24,
                  pick("音频", "Audio"), active_tab_ == 5)) {
        active_tab_ = 5;
        clearMenus();
    }
    cy += 30;
    if (ui.button(kIdTabSkeletalMeshes, cx, cy, tab_w, 24, pick("骨骼网格体", "Skeletal Meshes"),
                  active_tab_ == 6)) {
        active_tab_ = 6;
        clearMenus();
    }
    if (ui.button(kIdTabAnimations, cx + tab_w + tab_gap, cy, cw - tab_w - tab_gap, 24,
                  pick("骨骼动作", "Animations"), active_tab_ == 7)) {
        active_tab_ = 7;
        clearMenus();
    }
    cy += 30;

    const int bottom = y() + height();
    if (material_view_) {
        const bool show_materials = active_tab_ == 0;
        material_view_->visible = show_materials;
        if (show_materials) material_view_->setBounds(cx, cy, cw, std::max(0, bottom - cy));
    }
    if (instance_view_) {
        const bool show_instances = active_tab_ == 1;
        instance_view_->visible = show_instances;
        if (show_instances) instance_view_->setBounds(cx, cy, cw, std::max(0, bottom - cy));
    }
    if (custom_node_view_) {
        const bool show_nodes = active_tab_ == 2;
        custom_node_view_->visible = show_nodes;
        if (show_nodes) custom_node_view_->setBounds(cx, cy, cw, std::max(0, bottom - cy));
    }
    if (texture_view_) {
        const bool show_textures = active_tab_ == 3;
        texture_view_->visible = show_textures;
        if (show_textures) texture_view_->setBounds(cx, cy, cw, std::max(0, bottom - cy));
    }
    if (audio_view_) {
        const bool show_audios = active_tab_ == 5;
        audio_view_->visible = show_audios;
        if (show_audios) audio_view_->setBounds(cx, cy, cw, std::max(0, bottom - cy));
    }
    if (mesh_view_) {
        const bool show_meshes = active_tab_ == 4;
        mesh_view_->visible = show_meshes;
        if (show_meshes) mesh_view_->setBounds(cx, cy, cw, std::max(0, bottom - cy));
    }
    if (skeletal_mesh_view_) {
        const bool show_skeletal = active_tab_ == 6;
        skeletal_mesh_view_->visible = show_skeletal;
        if (show_skeletal) skeletal_mesh_view_->setBounds(cx, cy, cw, std::max(0, bottom - cy));
    }
    if (animation_view_) {
        const bool show_animations = active_tab_ == 7;
        animation_view_->visible = show_animations;
        if (show_animations) animation_view_->setBounds(cx, cy, cw, std::max(0, bottom - cy));
    }
}

}  // namespace editor
}  // namespace cec

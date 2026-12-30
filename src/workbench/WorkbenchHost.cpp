#include "workbench/WorkbenchHost.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>

#include "app/EditorFormat.h"
#include "diagnostics/Log.h"
#include "editor/DockState.h"
#include "editor/AudioService.h"
#include "editor/EditorContext.h"
#include "editor/EditorDocument.h"
#include "editor/EditorStatus.h"
#include "editor/EditorTypes.h"
#include "editor/MaterialService.h"
#include "editor/MeshService.h"
#include "editor/SelectionState.h"
#include "editor/TextureService.h"
#include "i18n/I18n.h"
#include "scene/Actor.h"
#include "scene/ActorClasses.h"
#include "workbench/ClassEditorWorkbench.h"
#include "workbench/AudioEditorWorkbench.h"
#include "workbench/EverythingEditorWorkbench.h"
#include "workbench/MainWorkbench.h"
#include "workbench/MaterialEditorWorkbench.h"
#include "workbench/StaticMeshEditorWorkbench.h"
#include "workbench/TextureEditorWorkbench.h"

namespace cec {
namespace editor {

namespace detail_workbenchhost {

constexpr const char* kMainTabId = "main";
constexpr const char* kClassTabPrefix = "class:";
constexpr const char* kMaterialTabPrefix = "material:";
constexpr const char* kTextureTabPrefix = "texture:";
constexpr const char* kAudioTabPrefix = "audio:";
constexpr const char* kEverythingTabPrefix = "everything:";
constexpr const char* kEverythingTabKey = "workspace";
constexpr const char* kStaticMeshTabPrefix = "static_mesh:";

std::string classTabId(const std::string& type_key) { return std::string(kClassTabPrefix) + type_key; }

std::string materialTabId(const std::string& material_id) {
    return std::string(kMaterialTabPrefix) + material_id;
}

std::string textureTabId(const std::string& relative_path) {
    return std::string(kTextureTabPrefix) + relative_path;
}

std::string audioTabId(const std::string& relative_path) {
    return std::string(kAudioTabPrefix) + relative_path;
}

std::string everythingTabId() { return std::string(kEverythingTabPrefix) + kEverythingTabKey; }

std::string staticMeshTabId(const std::string& relative_path) {
    return std::string(kStaticMeshTabPrefix) + relative_path;
}

bool parseTabId(const std::string& tab_id, WorkbenchKind* kind, std::string* key) {
    if (tab_id == kMainTabId) {
        if (kind) *kind = WorkbenchKind::Main;
        if (key) key->clear();
        return true;
    }
    const std::string class_prefix = kClassTabPrefix;
    if (tab_id.rfind(class_prefix, 0) == 0) {
        if (kind) *kind = WorkbenchKind::ClassEditor;
        if (key) *key = tab_id.substr(class_prefix.size());
        return true;
    }
    const std::string material_prefix = kMaterialTabPrefix;
    if (tab_id.rfind(material_prefix, 0) == 0) {
        if (kind) *kind = WorkbenchKind::MaterialEditor;
        if (key) *key = tab_id.substr(material_prefix.size());
        return true;
    }
    const std::string texture_prefix = kTextureTabPrefix;
    if (tab_id.rfind(texture_prefix, 0) == 0) {
        if (kind) *kind = WorkbenchKind::TextureEditor;
        if (key) *key = tab_id.substr(texture_prefix.size());
        return true;
    }
    const std::string audio_prefix = kAudioTabPrefix;
    if (tab_id.rfind(audio_prefix, 0) == 0) {
        if (kind) *kind = WorkbenchKind::AudioEditor;
        if (key) *key = tab_id.substr(audio_prefix.size());
        return true;
    }
    const std::string everything_prefix = kEverythingTabPrefix;
    if (tab_id.rfind(everything_prefix, 0) == 0) {
        if (kind) *kind = WorkbenchKind::EverythingEditor;
        if (key) *key = tab_id.substr(everything_prefix.size());
        return true;
    }
    const std::string static_mesh_prefix = kStaticMeshTabPrefix;
    if (tab_id.rfind(static_mesh_prefix, 0) == 0) {
        if (kind) *kind = WorkbenchKind::StaticMeshEditor;
        if (key) *key = tab_id.substr(static_mesh_prefix.size());
        return true;
    }
    return false;
}

double msSince(std::chrono::steady_clock::time_point since) {
    return static_cast<double>(
               std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - since).count()) /
           1000.0;
}

}  // namespace detail_workbenchhost
using namespace detail_workbenchhost;

void WorkbenchHost::registerMainWorkbench(MainWorkbench* main_workbench) {
    tabs_.clear();
    main_workbench_ = main_workbench;
    active_tab_index_ = 0;
    previous_tab_id_.clear();
    has_previous_tab_ = false;
    if (!main_workbench_) return;
    TabEntry main_tab;
    main_tab.id = kMainTabId;
    main_tab.kind = WorkbenchKind::Main;
    main_tab.workbench = main_workbench_;
    tabs_.push_back(std::move(main_tab));
    syncTabVisibility();
}

void WorkbenchHost::releaseWorkbenches() {
    if (layer_) {
        for (size_t i = 1; i < tabs_.size(); ++i) {
            if (tabs_[i].workbench) layer_->removeChild(tabs_[i].workbench);
        }
    }
    tabs_.clear();
    main_workbench_ = nullptr;
    active_tab_index_ = 0;
    previous_tab_id_.clear();
    has_previous_tab_ = false;
}

void WorkbenchHost::syncTabVisibility() {
    if (main_workbench_) main_workbench_->visible = activeWorkbench() == WorkbenchKind::Main;
    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
        if (tabs_[static_cast<size_t>(i)].kind == WorkbenchKind::Main) continue;
        if (tabs_[static_cast<size_t>(i)].workbench) {
            tabs_[static_cast<size_t>(i)].workbench->visible = (i == active_tab_index_);
        }
    }
}

int WorkbenchHost::findTabIndex(const std::string& tab_id) const {
    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
        if (tabs_[static_cast<size_t>(i)].id == tab_id) return i;
    }
    return -1;
}

WorkbenchHost::TabEntry* WorkbenchHost::activeTab() {
    if (active_tab_index_ < 0 || active_tab_index_ >= static_cast<int>(tabs_.size())) return nullptr;
    return &tabs_[static_cast<size_t>(active_tab_index_)];
}

WorkbenchKind WorkbenchHost::activeWorkbench() const {
    if (active_tab_index_ < 0 || active_tab_index_ >= static_cast<int>(tabs_.size())) return WorkbenchKind::Main;
    return tabs_[static_cast<size_t>(active_tab_index_)].kind;
}

WorkbenchKind WorkbenchHost::previousWorkbench() const {
    const int index = findTabIndex(previous_tab_id_);
    if (index < 0) return WorkbenchKind::Main;
    return tabs_[static_cast<size_t>(index)].kind;
}

void WorkbenchHost::prepareTab(int index) {
    if (!ctx_ || index < 0 || index >= static_cast<int>(tabs_.size())) return;
    TabEntry& tab = tabs_[static_cast<size_t>(index)];
    if (tab.kind == WorkbenchKind::Main || !tab.workbench) return;
    const auto t_prepare = std::chrono::steady_clock::now();
    tab.workbench->layoutWorkbench(ctx_->window.width(), ctx_->layout.bottom_bar_.y);
    if (tab.class_editor) tab.class_editor->prepare();
    else if (tab.material_editor) tab.material_editor->prepare();
    else if (tab.everything_editor) tab.everything_editor->prepare();
    else if (tab.static_mesh_editor) tab.static_mesh_editor->prepare();
    const char* kind_name = "texture";
    if (tab.kind == WorkbenchKind::ClassEditor) kind_name = "class";
    else if (tab.kind == WorkbenchKind::MaterialEditor) kind_name = "material";
    else if (tab.kind == WorkbenchKind::AudioEditor) kind_name = "audio";
    else if (tab.kind == WorkbenchKind::EverythingEditor) kind_name = "everything";
    else if (tab.kind == WorkbenchKind::StaticMeshEditor) kind_name = "static_mesh";
    LOG_FILE_INFO("workbench prepare timing: {} {} {} ms", kind_name, tab.key,
                  formatString("%.1f", msSince(t_prepare)));
}

void WorkbenchHost::activateTabIndex(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    if (index == active_tab_index_) {
        syncTabVisibility();
        return;
    }
    const int old_index = active_tab_index_;
    if (old_index >= 0 && old_index < static_cast<int>(tabs_.size())) {
        if (tabs_[static_cast<size_t>(old_index)].class_editor) {
            tabs_[static_cast<size_t>(old_index)].class_editor->onDeactivated();
        }
        if (tabs_[static_cast<size_t>(old_index)].material_editor) {
            tabs_[static_cast<size_t>(old_index)].material_editor->onDeactivated();
        }
        if (tabs_[static_cast<size_t>(old_index)].texture_editor) {
            tabs_[static_cast<size_t>(old_index)].texture_editor->onDeactivated();
        }
        if (tabs_[static_cast<size_t>(old_index)].audio_editor) {
            tabs_[static_cast<size_t>(old_index)].audio_editor->onDeactivated();
        }
        if (tabs_[static_cast<size_t>(old_index)].everything_editor) {
            tabs_[static_cast<size_t>(old_index)].everything_editor->onDeactivated();
        }
        if (tabs_[static_cast<size_t>(old_index)].static_mesh_editor) {
            tabs_[static_cast<size_t>(old_index)].static_mesh_editor->onDeactivated();
        }
        previous_tab_id_ = tabs_[static_cast<size_t>(old_index)].id;
        has_previous_tab_ = true;
    }
    active_tab_index_ = index;
    if (ctx_) {
        ctx_->ui.closePopup();
        ctx_->ui.cancelEditing();
    }
    syncTabVisibility();
    if (tabs_[static_cast<size_t>(index)].class_editor) {
        tabs_[static_cast<size_t>(index)].class_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(index)].material_editor) {
        tabs_[static_cast<size_t>(index)].material_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(index)].texture_editor) {
        tabs_[static_cast<size_t>(index)].texture_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(index)].audio_editor) {
        tabs_[static_cast<size_t>(index)].audio_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(index)].everything_editor) {
        tabs_[static_cast<size_t>(index)].everything_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(index)].static_mesh_editor) {
        tabs_[static_cast<size_t>(index)].static_mesh_editor->onActivated();
    }
}

void WorkbenchHost::switchWorkbench(WorkbenchKind kind) {
    if (kind == WorkbenchKind::Main) {
        const int index = findTabIndex(kMainTabId);
        if (index >= 0) activateTabIndex(index);
        return;
    }
    if (activeWorkbench() == kind) return;
    if (const TabEntry* current = activeTab()) {
        if (current->kind == kind) return;
    }
    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
        if (tabs_[static_cast<size_t>(i)].kind == kind) {
            activateTabIndex(i);
            return;
        }
    }
}

int WorkbenchHost::createClassEditorTab(const core::Actor& actor) {
    if (!ctx_) return -1;
    core::ensureBuiltinActorClasses();
    const std::string type_key = actor.effectiveTypeKey() ? actor.effectiveTypeKey() : "";
    if (type_key.empty()) return -1;
    const std::string tab_id = classTabId(type_key);
    const int existing = findTabIndex(tab_id);
    if (existing >= 0) return existing;
    const auto t_create = std::chrono::steady_clock::now();
    std::unique_ptr<ClassEditorWorkbench> workbench = std::make_unique<ClassEditorWorkbench>(*ctx_);
    if (workbench->openForActor(actor) != 0) return -1;
    workbench->setClassEditorCameraSpeed(class_editor_camera_speed_);
    workbench->visible = false;
    if (!layer_) return -1;
    ClassEditorWorkbench* raw = static_cast<ClassEditorWorkbench*>(layer_->addChild(std::move(workbench)));
    TabEntry tab;
    tab.id = tab_id;
    tab.kind = WorkbenchKind::ClassEditor;
    tab.key = type_key;
    tab.workbench = raw;
    tab.class_editor = raw;
    tabs_.push_back(std::move(tab));
    LOG_FILE_INFO("workbench create timing: class {} {} ms", type_key, formatString("%.1f", msSince(t_create)));
    return static_cast<int>(tabs_.size()) - 1;
}

int WorkbenchHost::createMaterialEditorTab(const std::string& material_id) {
    if (!ctx_ || material_id.empty()) return -1;
    const std::string tab_id = materialTabId(material_id);
    const int existing = findTabIndex(tab_id);
    if (existing >= 0) return existing;
    const auto t_create = std::chrono::steady_clock::now();
    std::unique_ptr<MaterialEditorWorkbench> workbench = std::make_unique<MaterialEditorWorkbench>(*ctx_);
    if (workbench->openForMaterial(material_id) != 0) {
        LOG_FILE_WARN("material editor open failed: {}", material_id);
        ctx_->status.setStatusTransient(pick("材质不存在或无法打开", "Material not found"), 3.0f);
        return -1;
    }
    workbench->visible = false;
    if (!layer_) return -1;
    MaterialEditorWorkbench* raw = static_cast<MaterialEditorWorkbench*>(layer_->addChild(std::move(workbench)));
    TabEntry tab;
    tab.id = tab_id;
    tab.kind = WorkbenchKind::MaterialEditor;
    tab.key = material_id;
    tab.workbench = raw;
    tab.material_editor = raw;
    tabs_.push_back(std::move(tab));
    LOG_FILE_INFO("workbench create timing: material {} {} ms", material_id, formatString("%.1f", msSince(t_create)));
    return static_cast<int>(tabs_.size()) - 1;
}

int WorkbenchHost::createTextureEditorTab(const std::string& relative_path, core::TextureAssetData* pending_data) {
    if (!ctx_ || relative_path.empty()) return -1;
    const std::string tab_id = textureTabId(relative_path);
    const int existing = findTabIndex(tab_id);
    if (existing >= 0) return existing;
    const auto t_create = std::chrono::steady_clock::now();
    std::unique_ptr<TextureEditorWorkbench> workbench = std::make_unique<TextureEditorWorkbench>(*ctx_);
    if (pending_data) {
        workbench->openForPendingTexture(relative_path, std::move(*pending_data));
    } else if (workbench->openForTexture(relative_path) != 0) {
        LOG_FILE_WARN("texture editor open failed: {}", relative_path);
        ctx_->status.setStatusTransient(pick("纹理不存在或无法打开", "Texture not found"), 3.0f);
        return -1;
    }
    workbench->visible = false;
    if (!layer_) return -1;
    TextureEditorWorkbench* raw = static_cast<TextureEditorWorkbench*>(layer_->addChild(std::move(workbench)));
    TabEntry tab;
    tab.id = tab_id;
    tab.kind = WorkbenchKind::TextureEditor;
    tab.key = relative_path;
    tab.workbench = raw;
    tab.texture_editor = raw;
    tabs_.push_back(std::move(tab));
    LOG_FILE_INFO("workbench create timing: texture {} {} ms", relative_path, formatString("%.1f", msSince(t_create)));
    return static_cast<int>(tabs_.size()) - 1;
}

int WorkbenchHost::createAudioEditorTab(const std::string& relative_path) {
    if (!ctx_ || relative_path.empty()) return -1;
    const std::string tab_id = audioTabId(relative_path);
    const int existing = findTabIndex(tab_id);
    if (existing >= 0) return existing;
    const auto t_create = std::chrono::steady_clock::now();
    std::unique_ptr<AudioEditorWorkbench> workbench = std::make_unique<AudioEditorWorkbench>(*ctx_);
    if (workbench->openForAudio(relative_path) != 0) {
        LOG_FILE_WARN("audio editor open failed: {}", relative_path);
        ctx_->status.setStatusTransient(pick("音频不存在或无法打开", "Audio not found or unreadable"), 3.0f);
        return -1;
    }
    workbench->visible = false;
    if (!layer_) return -1;
    AudioEditorWorkbench* raw = static_cast<AudioEditorWorkbench*>(layer_->addChild(std::move(workbench)));
    TabEntry tab;
    tab.id = tab_id;
    tab.kind = WorkbenchKind::AudioEditor;
    tab.key = relative_path;
    tab.workbench = raw;
    tab.audio_editor = raw;
    tabs_.push_back(std::move(tab));
    LOG_FILE_INFO("workbench create timing: audio {} {} ms", relative_path, formatString("%.1f", msSince(t_create)));
    return static_cast<int>(tabs_.size()) - 1;
}

int WorkbenchHost::createEverythingEditorTab() {
    if (!ctx_) return -1;
    const std::string tab_id = everythingTabId();
    const int existing = findTabIndex(tab_id);
    if (existing >= 0) return existing;
    const auto t_create = std::chrono::steady_clock::now();
    std::unique_ptr<EverythingEditorWorkbench> workbench = std::make_unique<EverythingEditorWorkbench>(*ctx_);
    workbench->visible = false;
    if (!layer_) return -1;
    EverythingEditorWorkbench* raw = static_cast<EverythingEditorWorkbench*>(layer_->addChild(std::move(workbench)));
    TabEntry tab;
    tab.id = tab_id;
    tab.kind = WorkbenchKind::EverythingEditor;
    tab.key = kEverythingTabKey;
    tab.workbench = raw;
    tab.everything_editor = raw;
    tabs_.push_back(std::move(tab));
    LOG_FILE_INFO("workbench create timing: everything {} ms", formatString("%.1f", msSince(t_create)));
    return static_cast<int>(tabs_.size()) - 1;
}

int WorkbenchHost::createStaticMeshEditorTab(const std::string& relative_path) {
    if (!ctx_ || relative_path.empty()) return -1;
    const std::string tab_id = staticMeshTabId(relative_path);
    const int existing = findTabIndex(tab_id);
    if (existing >= 0) return existing;
    const auto t_create = std::chrono::steady_clock::now();
    std::unique_ptr<StaticMeshEditorWorkbench> workbench = std::make_unique<StaticMeshEditorWorkbench>(*ctx_);
    if (workbench->openForMesh(relative_path) != 0) {
        LOG_FILE_WARN("static mesh editor open failed: {}", relative_path);
        ctx_->status.setStatusTransient(pick("网格体不存在或无法打开", "Mesh not found or unreadable"), 3.0f);
        return -1;
    }
    workbench->visible = false;
    if (!layer_) return -1;
    StaticMeshEditorWorkbench* raw = static_cast<StaticMeshEditorWorkbench*>(layer_->addChild(std::move(workbench)));
    TabEntry tab;
    tab.id = tab_id;
    tab.kind = WorkbenchKind::StaticMeshEditor;
    tab.key = relative_path;
    tab.workbench = raw;
    tab.static_mesh_editor = raw;
    tabs_.push_back(std::move(tab));
    LOG_FILE_INFO("workbench create timing: static_mesh {} {} ms", relative_path,
                  formatString("%.1f", msSince(t_create)));
    return static_cast<int>(tabs_.size()) - 1;
}

void WorkbenchHost::removeTabAt(int index, bool persist) {
    if (index <= 0 || index >= static_cast<int>(tabs_.size())) return;
    TabEntry& closing = tabs_[static_cast<size_t>(index)];
    if (persist) {
        if (closing.class_editor) closing.class_editor->persistData();
        if (closing.material_editor) closing.material_editor->persistMaterialData();
    }
    const bool closing_active = (index == active_tab_index_);
    std::string fallback_id = kMainTabId;
    if (closing_active) {
        if (!previous_tab_id_.empty() && previous_tab_id_ != closing.id &&
            findTabIndex(previous_tab_id_) >= 0) {
            fallback_id = previous_tab_id_;
        } else if (index + 1 < static_cast<int>(tabs_.size())) {
            fallback_id = tabs_[static_cast<size_t>(index + 1)].id;
        } else if (index > 0) {
            fallback_id = tabs_[static_cast<size_t>(index - 1)].id;
        }
    }
    if (previous_tab_id_ == closing.id) {
        previous_tab_id_.clear();
        has_previous_tab_ = false;
    }
    Workbench* closing_workbench = closing.workbench;
    tabs_.erase(tabs_.begin() + index);
    if (layer_ && closing_workbench) layer_->removeChild(closing_workbench);
    if (!closing_active) {
        if (index < active_tab_index_) --active_tab_index_;
        syncTabVisibility();
        return;
    }
    const int fallback_index = std::max(0, findTabIndex(fallback_id));
    active_tab_index_ = fallback_index;
    if (ctx_) {
        ctx_->ui.closePopup();
        ctx_->ui.cancelEditing();
    }
    syncTabVisibility();
    if (tabs_[static_cast<size_t>(fallback_index)].class_editor) {
        tabs_[static_cast<size_t>(fallback_index)].class_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(fallback_index)].material_editor) {
        tabs_[static_cast<size_t>(fallback_index)].material_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(fallback_index)].texture_editor) {
        tabs_[static_cast<size_t>(fallback_index)].texture_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(fallback_index)].audio_editor) {
        tabs_[static_cast<size_t>(fallback_index)].audio_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(fallback_index)].everything_editor) {
        tabs_[static_cast<size_t>(fallback_index)].everything_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(fallback_index)].static_mesh_editor) {
        tabs_[static_cast<size_t>(fallback_index)].static_mesh_editor->onActivated();
    }
}

void WorkbenchHost::clearNonMainTabs() {
    if (layer_) {
        for (size_t i = 1; i < tabs_.size(); ++i) {
            if (tabs_[i].workbench) layer_->removeChild(tabs_[i].workbench);
        }
    }
    if (tabs_.size() > 1) tabs_.resize(1);
    active_tab_index_ = 0;
    previous_tab_id_.clear();
    has_previous_tab_ = false;
    if (ctx_) {
        ctx_->ui.closePopup();
        ctx_->ui.cancelEditing();
    }
    syncTabVisibility();
}

void WorkbenchHost::openClassEditorForSelectedActor() {
    if (!ctx_) return;
    core::Actor* actor = ctx_->document.world_.findActor(ctx_->selection.selected_object_id_);
    if (!actor) return;
    openClassEditorForActor(*actor);
}

void WorkbenchHost::openClassEditorForActor(const core::Actor& actor) {
    if (!ctx_) return;
    core::ensureBuiltinActorClasses();
    const std::string type_key = actor.effectiveTypeKey() ? actor.effectiveTypeKey() : "";
    if (type_key.empty()) return;
    const int existing = findTabIndex(classTabId(type_key));
    if (existing >= 0) {
        if (tabs_[static_cast<size_t>(existing)].class_editor &&
            !tabs_[static_cast<size_t>(existing)].class_editor->modified()) {
            tabs_[static_cast<size_t>(existing)].class_editor->openForActor(actor);
            prepareTab(existing);
        }
        activateTabIndex(existing);
        return;
    }
    const int index = createClassEditorTab(actor);
    if (index >= 0) {
        prepareTab(index);
        activateTabIndex(index);
    }
}

void WorkbenchHost::openClassEditorForClass(const std::string& type_key) {
    if (!ctx_ || type_key.empty()) return;
    core::ensureBuiltinActorClasses();
    if (!core::findActorClass(type_key)) return;
    core::Actor probe;
    probe.setRuntimeTypeKey(type_key);
    openClassEditorForActor(probe);
}

void WorkbenchHost::openMaterialEditor(const std::string& material_id) {
    if (!ctx_ || material_id.empty()) return;
    const int existing = findTabIndex(materialTabId(material_id));
    if (existing >= 0) {
        prepareTab(existing);
        activateTabIndex(existing);
        return;
    }
    const int index = createMaterialEditorTab(material_id);
    if (index >= 0) {
        prepareTab(index);
        activateTabIndex(index);
    }
}

void WorkbenchHost::openMaterialBrowser() {
    if (ctx_) ctx_->dock.openMaterialBrowser();
}

void WorkbenchHost::openTextureEditor(const std::string& relative_path) {
    if (!ctx_ || relative_path.empty()) return;
    const int existing = findTabIndex(textureTabId(relative_path));
    if (existing >= 0) {
        if (tabs_[static_cast<size_t>(existing)].texture_editor) {
            tabs_[static_cast<size_t>(existing)].texture_editor->reloadFromDisk();
        }
        prepareTab(existing);
        activateTabIndex(existing);
        return;
    }
    const int index = createTextureEditorTab(relative_path);
    if (index >= 0) {
        prepareTab(index);
        activateTabIndex(index);
    }
}

void WorkbenchHost::openPendingTextureEditor(const std::string& relative_path, core::TextureAssetData data) {
    if (!ctx_ || relative_path.empty()) return;
    const int existing = findTabIndex(textureTabId(relative_path));
    if (existing >= 0 && tabs_[static_cast<size_t>(existing)].texture_editor) {
        tabs_[static_cast<size_t>(existing)].texture_editor->openForPendingTexture(relative_path, std::move(data));
        prepareTab(existing);
        activateTabIndex(existing);
        return;
    }
    const int index = createTextureEditorTab(relative_path, &data);
    if (index >= 0) {
        prepareTab(index);
        activateTabIndex(index);
    }
}

void WorkbenchHost::openAudioEditor(const std::string& relative_path) {
    if (!ctx_ || relative_path.empty()) return;
    const int existing = findTabIndex(audioTabId(relative_path));
    if (existing >= 0) {
        prepareTab(existing);
        activateTabIndex(existing);
        return;
    }
    const int index = createAudioEditorTab(relative_path);
    if (index >= 0) {
        prepareTab(index);
        activateTabIndex(index);
    }
}

void WorkbenchHost::openEverythingEditor() {
    if (!ctx_) return;
    const int existing = findTabIndex(everythingTabId());
    if (existing >= 0) {
        prepareTab(existing);
        activateTabIndex(existing);
        return;
    }
    const int index = createEverythingEditorTab();
    if (index >= 0) {
        prepareTab(index);
        activateTabIndex(index);
    }
}

void WorkbenchHost::openStaticMeshEditor(const std::string& relative_path) {
    if (!ctx_ || relative_path.empty()) return;
    const int existing = findTabIndex(staticMeshTabId(relative_path));
    if (existing >= 0) {
        prepareTab(existing);
        activateTabIndex(existing);
        return;
    }
    const int index = createStaticMeshEditorTab(relative_path);
    if (index >= 0) {
        prepareTab(index);
        activateTabIndex(index);
    }
}

void WorkbenchHost::notifyTexturePathRenamed(const std::string& old_path, const std::string& new_path) {
    if (old_path.empty() || new_path.empty() || old_path == new_path) return;
    const std::string old_tab_id = textureTabId(old_path);
    const std::string new_tab_id = textureTabId(new_path);
    for (TabEntry& tab : tabs_) {
        if (tab.texture_editor && tab.key == old_path) {
            tab.id = new_tab_id;
            tab.key = new_path;
            if (previous_tab_id_ == old_tab_id) previous_tab_id_ = new_tab_id;
            tab.texture_editor->onTexturePathRenamed(old_path, new_path);
        }
        if (tab.material_editor) tab.material_editor->replaceTexturePath(old_path, new_path);
    }
}

void WorkbenchHost::resetMaterialEditorForDeletedMaterial(const std::string& material_id) {
    const int index = findTabIndex(materialTabId(material_id));
    if (index >= 0) removeTabAt(index, false);
}

void WorkbenchHost::resetAudioEditorForDeletedAudio(const std::string& relative_path) {
    const int index = findTabIndex(audioTabId(relative_path));
    if (index >= 0) removeTabAt(index, false);
}

void WorkbenchHost::resetTextureEditorForDeletedTexture(const std::string& relative_path) {
    const int index = findTabIndex(textureTabId(relative_path));
    if (index >= 0) removeTabAt(index, false);
}

void WorkbenchHost::resetStaticMeshEditorForDeletedMesh(const std::string& relative_path) {
    const int index = findTabIndex(staticMeshTabId(relative_path));
    if (index >= 0) removeTabAt(index, false);
}

void WorkbenchHost::returnToMainWorkbench() {
    if (activeWorkbench() == WorkbenchKind::Main) return;
    const int index = findTabIndex(kMainTabId);
    if (index >= 0) activateTabIndex(index);
}

void WorkbenchHost::switchToPreviousWorkbench() {
    if (!has_previous_tab_ || previous_tab_id_.empty()) return;
    const int index = findTabIndex(previous_tab_id_);
    if (index < 0 || index == active_tab_index_) return;
    activateTabIndex(index);
}

std::string WorkbenchHost::editingMaterialId() const {
    if (active_tab_index_ < 0 || active_tab_index_ >= static_cast<int>(tabs_.size())) return std::string();
    const TabEntry& tab = tabs_[static_cast<size_t>(active_tab_index_)];
    if (tab.kind != WorkbenchKind::MaterialEditor) return std::string();
    return tab.key;
}

std::string WorkbenchHost::editingTexturePath() const {
    if (active_tab_index_ < 0 || active_tab_index_ >= static_cast<int>(tabs_.size())) return std::string();
    const TabEntry& tab = tabs_[static_cast<size_t>(active_tab_index_)];
    if (tab.kind != WorkbenchKind::TextureEditor) return std::string();
    return tab.key;
}

std::string WorkbenchHost::editingAudioPath() const {
    if (active_tab_index_ < 0 || active_tab_index_ >= static_cast<int>(tabs_.size())) return std::string();
    const TabEntry& tab = tabs_[static_cast<size_t>(active_tab_index_)];
    if (tab.kind != WorkbenchKind::AudioEditor) return std::string();
    return tab.key;
}

void WorkbenchHost::notifyMaterialEditorIdChanged(const std::string& old_id, const std::string& new_id) {
    if (old_id.empty() || new_id.empty() || old_id == new_id) return;
    const std::string old_tab_id = materialTabId(old_id);
    int index = findTabIndex(old_tab_id);
    if (index < 0) {
        for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
            if (tabs_[static_cast<size_t>(i)].kind == WorkbenchKind::MaterialEditor &&
                tabs_[static_cast<size_t>(i)].key == old_id) {
                index = i;
                break;
            }
        }
    }
    if (index < 0) return;
    const std::string new_tab_id = materialTabId(new_id);
    tabs_[static_cast<size_t>(index)].id = new_tab_id;
    tabs_[static_cast<size_t>(index)].key = new_id;
    if (previous_tab_id_ == old_tab_id) previous_tab_id_ = new_tab_id;
}

WorkbenchTabInfo WorkbenchHost::workbenchTabAt(int index) const {
    WorkbenchTabInfo info;
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return info;
    const TabEntry& tab = tabs_[static_cast<size_t>(index)];
    info.id = tab.id;
    info.kind = tab.kind;
    info.active = (index == active_tab_index_);
    info.closable = tab.kind != WorkbenchKind::Main;
    if (tab.kind == WorkbenchKind::Main) {
        info.title = tr(Str::WorkbenchMain);
    } else if (tab.kind == WorkbenchKind::ClassEditor && tab.class_editor) {
        info.title = tab.class_editor->className().empty() ? tab.key : tab.class_editor->className();
        info.dirty = tab.class_editor->modified();
    } else if (tab.kind == WorkbenchKind::MaterialEditor && tab.material_editor) {
        info.title = tab.material_editor->displayName().empty() ? tab.key : tab.material_editor->displayName();
        info.dirty = tab.material_editor->modified();
    } else if (tab.kind == WorkbenchKind::TextureEditor && tab.texture_editor) {
        info.title = tab.texture_editor->displayName().empty() ? tab.key : tab.texture_editor->displayName();
        info.dirty = tab.texture_editor->modified();
    } else if (tab.kind == WorkbenchKind::AudioEditor && tab.audio_editor) {
        info.title = tab.audio_editor->displayName().empty() ? tab.key : tab.audio_editor->displayName();
        info.dirty = tab.audio_editor->modified();
    } else if (tab.kind == WorkbenchKind::EverythingEditor) {
        info.title = pick("万物编辑器", "Everything Editor");
        if (tab.everything_editor) info.dirty = tab.everything_editor->modified();
    } else if (tab.kind == WorkbenchKind::StaticMeshEditor && tab.static_mesh_editor) {
        info.title = tab.static_mesh_editor->displayName().empty() ? tab.key : tab.static_mesh_editor->displayName();
        info.dirty = tab.static_mesh_editor->modified();
    }
    return info;
}

void WorkbenchHost::activateWorkbenchTab(const std::string& tab_id) {
    const int index = findTabIndex(tab_id);
    if (index >= 0) activateTabIndex(index);
}

void WorkbenchHost::closeWorkbenchTab(const std::string& tab_id) {
    const int index = findTabIndex(tab_id);
    if (index > 0) removeTabAt(index, true);
}

void WorkbenchHost::persistClassEditorData() {
    for (TabEntry& tab : tabs_) {
        if (tab.class_editor) tab.class_editor->persistData();
    }
}

void WorkbenchHost::persistWorkbenchDataBeforeSave() {
    for (TabEntry& tab : tabs_) {
        if (tab.class_editor) tab.class_editor->persistData();
        if (tab.material_editor) tab.material_editor->persistMaterialData();
    }
    syncProjectTabs();
}

void WorkbenchHost::syncWorkbenchTabsToProject() { syncProjectTabs(); }

void WorkbenchHost::syncProjectTabs() {
    if (!ctx_) return;
    std::vector<std::string> ids;
    ids.reserve(tabs_.size());
    for (const TabEntry& tab : tabs_) ids.push_back(tab.id);
    ctx_->document.project_.openedTabs() = std::move(ids);
    if (active_tab_index_ >= 0 && active_tab_index_ < static_cast<int>(tabs_.size())) {
        ctx_->document.project_.setFocusedTab(tabs_[static_cast<size_t>(active_tab_index_)].id);
    } else {
        ctx_->document.project_.setFocusedTab(kMainTabId);
    }
}

void WorkbenchHost::resetClassEditorTemplate() { clearNonMainTabs(); }

void WorkbenchHost::restoreWorkbenchTabs(const std::vector<std::string>& tab_ids, const std::string& focused_id) {
    if (!ctx_) return;
    clearNonMainTabs();
    for (const std::string& tab_id : tab_ids) {
        if (tab_id == kMainTabId) continue;
        WorkbenchKind kind = WorkbenchKind::Main;
        std::string key;
        if (!parseTabId(tab_id, &kind, &key) || key.empty()) continue;
        if (kind == WorkbenchKind::ClassEditor) {
            core::ensureBuiltinActorClasses();
            if (!core::findActorClass(key)) continue;
            if (findTabIndex(classTabId(key)) >= 0) continue;
            core::Actor probe;
            probe.setRuntimeTypeKey(key);
            createClassEditorTab(probe);
        } else if (kind == WorkbenchKind::MaterialEditor) {
            if (!ctx_->materials.materials_.find(key)) continue;
            if (findTabIndex(materialTabId(key)) >= 0) continue;
            createMaterialEditorTab(key);
        } else if (kind == WorkbenchKind::TextureEditor) {
            if (!ctx_->textures.exists(key)) continue;
            if (findTabIndex(textureTabId(key)) >= 0) continue;
            createTextureEditorTab(key);
        } else if (kind == WorkbenchKind::AudioEditor) {
            if (!ctx_->audios.exists(key)) continue;
            if (findTabIndex(audioTabId(key)) >= 0) continue;
            createAudioEditorTab(key);
        } else if (kind == WorkbenchKind::EverythingEditor) {
            if (findTabIndex(everythingTabId()) >= 0) continue;
            createEverythingEditorTab();
        } else if (kind == WorkbenchKind::StaticMeshEditor) {
            if (!ctx_->meshes.exists(key)) continue;
            if (findTabIndex(staticMeshTabId(key)) >= 0) continue;
            createStaticMeshEditorTab(key);
        }
    }
    int focus = findTabIndex(focused_id);
    if (focus < 0) focus = 0;
    if (focus != 0) prepareTab(focus);
    if (focus == active_tab_index_) {
        syncTabVisibility();
        return;
    }
    active_tab_index_ = focus;
    if (ctx_) {
        ctx_->ui.closePopup();
        ctx_->ui.cancelEditing();
    }
    syncTabVisibility();
    if (tabs_[static_cast<size_t>(focus)].class_editor) {
        tabs_[static_cast<size_t>(focus)].class_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(focus)].material_editor) {
        tabs_[static_cast<size_t>(focus)].material_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(focus)].texture_editor) {
        tabs_[static_cast<size_t>(focus)].texture_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(focus)].audio_editor) {
        tabs_[static_cast<size_t>(focus)].audio_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(focus)].everything_editor) {
        tabs_[static_cast<size_t>(focus)].everything_editor->onActivated();
    } else if (tabs_[static_cast<size_t>(focus)].static_mesh_editor) {
        tabs_[static_cast<size_t>(focus)].static_mesh_editor->onActivated();
    }
}

void WorkbenchHost::closeClassEditorTabs(const std::vector<std::string>& type_keys) {
    for (const std::string& type_key : type_keys) {
        const int index = findTabIndex(classTabId(type_key));
        if (index > 0) removeTabAt(index, false);
    }
}

ClassEditorWorkbench* WorkbenchHost::classEditorWorkbench() {
    TabEntry* tab = activeTab();
    if (!tab || tab->kind != WorkbenchKind::ClassEditor) return nullptr;
    return tab->class_editor;
}

ClassEditorWorkbench* WorkbenchHost::classEditorWorkbenchForClass(const std::string& type_key) {
    const int index = findTabIndex(classTabId(type_key));
    if (index < 0) return nullptr;
    return tabs_[static_cast<size_t>(index)].class_editor;
}

float WorkbenchHost::classEditorCameraSpeed() const { return class_editor_camera_speed_; }

void WorkbenchHost::setClassEditorCameraSpeed(float speed) {
    class_editor_camera_speed_ = speed;
    for (TabEntry& tab : tabs_) {
        if (tab.class_editor) tab.class_editor->setClassEditorCameraSpeed(speed);
    }
}

void WorkbenchHost::layoutWorkbenches(int width, int height) {
    if (main_workbench_) main_workbench_->layoutWorkbench(width, height);
    for (TabEntry& tab : tabs_) {
        if (tab.kind == WorkbenchKind::Main || !tab.workbench) continue;
        tab.workbench->layoutWorkbench(width, height);
    }
}

void WorkbenchHost::handleActiveWorkbenchInput() {
    TabEntry* tab = activeTab();
    if (!tab) return;
    if (tab->class_editor) tab->class_editor->handleInput();
    else if (tab->material_editor) tab->material_editor->handleInput();
    else if (tab->texture_editor) tab->texture_editor->handleInput();
    else if (tab->audio_editor) tab->audio_editor->handleInput();
    else if (tab->everything_editor) tab->everything_editor->handleInput();
    else if (tab->static_mesh_editor) tab->static_mesh_editor->handleInput();
}

bool WorkbenchHost::handleActiveWorkbenchSave() {
    TabEntry* tab = activeTab();
    if (tab && tab->static_mesh_editor) {
        tab->static_mesh_editor->saveMesh();
        return true;
    }
    if (tab && tab->everything_editor) {
        tab->everything_editor->saveWorkingSettings();
        return true;
    }
    if (tab && tab->audio_editor) {
        tab->audio_editor->save();
        return true;
    }
    return false;
}

bool WorkbenchHost::handleActiveWorkbenchUndo() {
    TabEntry* tab = activeTab();
    if (!tab) return false;
    if (tab->static_mesh_editor) return true;
    if (tab->texture_editor) {
        tab->texture_editor->undo();
        return true;
    }
    if (tab->audio_editor) {
        tab->audio_editor->undo();
        return true;
    }
    return false;
}

bool WorkbenchHost::renderActiveWorkbenchViewport() {
    TabEntry* tab = activeTab();
    if (!tab) return false;
    if (tab->class_editor) {
        tab->class_editor->renderViewport();
        return true;
    }
    if (tab->material_editor) {
        tab->material_editor->renderViewport();
        return true;
    }
    if (tab->texture_editor) {
        return true;
    }
    if (tab->audio_editor) {
        return true;
    }
    if (tab->everything_editor) {
        tab->everything_editor->renderViewport();
        return true;
    }
    if (tab->static_mesh_editor) {
        tab->static_mesh_editor->renderViewport();
        return true;
    }
    return false;
}

bool WorkbenchHost::splitterHot() const {
    if (active_tab_index_ < 0 || active_tab_index_ >= static_cast<int>(tabs_.size())) return false;
    const TabEntry& tab = tabs_[static_cast<size_t>(active_tab_index_)];
    return tab.material_editor && tab.material_editor->splitterHot();
}

}  // namespace editor
}  // namespace cec

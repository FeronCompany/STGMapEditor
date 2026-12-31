#include "panels/CreateClassPanel.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <system_error>

#include "editor/EditorDialogContext.h"
#include "editor/EditorPorts.h"
#include "editor/EditorDocument.h"
#include "editor/ProjectWorkflow.h"
#include "editor/EditorStatus.h"
#include "editor/ProjectModule.h"
#include "editor/ProjectScaffold.h"
#include "i18n/I18n.h"
#include "scene/ActorClasses.h"
#include "scene/Project.h"
#include "script/ScriptInterpreter.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"

namespace cec {
namespace editor {

namespace detail_createclass {

std::string lowerText(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

bool containsNoCase(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    return lowerText(haystack).find(lowerText(needle)) != std::string::npos;
}

bool validIdentifier(const std::string& name) {
    if (name.empty()) return false;
    const char first = name[0];
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z') || first == '_')) return false;
    for (char c : name) {
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}

std::string trimText(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string componentNodeKey(const std::string& name) {
    const std::string key = lowerText(name);
    if (key == "component" || key == "actorcomponent") return "cpp_component";
    if (key == "static_mesh" || key == "staticmeshcomponent") return "cpp_static_mesh";
    if (key == "collider" || key == "collidercomponent") return "cpp_collider";
    return "";
}

bool writeNewFile(const std::filesystem::path& path, const std::string& content, std::string* out_error) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        if (out_error) *out_error = "file already exists: " + path.u8string();
        return false;
    }
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        if (out_error) *out_error = "cannot create directory: " + path.parent_path().u8string();
        return false;
    }
    std::ofstream out(path, std::ios::binary);
    if (!out.is_open()) {
        if (out_error) *out_error = "cannot write file: " + path.u8string();
        return false;
    }
    out << content;
    out.flush();
    if (!out.good()) {
        if (out_error) *out_error = "failed to write file: " + path.u8string();
        return false;
    }
    return true;
}

std::string readFileTail(const std::filesystem::path& path, size_t max_chars) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return std::string();
    std::ostringstream buffer;
    buffer << in.rdbuf();
    std::string text = buffer.str();
    if (text.size() > max_chars) text = text.substr(text.size() - max_chars);
    return text;
}

}  // namespace detail_createclass
using namespace detail_createclass;

CreateClassDialogPanel::CreateClassDialogPanel(EditorDialogContext ctx) : ctx_(ctx) {
    setDialogSize(720, 640);
    title_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 16, true)));
    sep_ = static_cast<core::UiSeparator*>(addChild(std::make_unique<core::UiSeparator>()));

    name_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    name_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&class_name_edit_)));

    type_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    type_script_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    type_script_btn_->setOnClick([this]() { script_type_ = true; });
    type_cpp_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    type_cpp_btn_->setOnClick([this]() {
        script_type_ = false;
        // C++ 类不能继承脚本类；组件基类及子类允许继承，无需清除。
        for (const TreeNode& node : tree_nodes_) {
            if (node.key == selected_key_ && node.is_script) {
                selected_key_.clear();
                break;
            }
        }
    });

    source_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    inherit_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    inherit_btn_->setOnClick([this]() { inherit_mode_ = true; });
    scratch_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    scratch_btn_->setOnClick([this]() {
        inherit_mode_ = false;
        selected_key_.clear();
    });

    search_field_ = static_cast<core::UiTextField*>(addChild(std::make_unique<core::UiTextField>(&search_edit_)));
    tree_header_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    tree_scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    tree_scroll_view_->setRowStep(26.0f);

    for (int i = 0; i < kMaxRows; ++i) {
        core::UiListRow* row =
            static_cast<core::UiListRow*>(tree_scroll_view_->addChild(std::make_unique<core::UiListRow>("")));
        tree_rows_[i] = row;
        row->visible = false;
        row_bindings_[i] = RowBinding();
        row->setOnClick([this, i]() {
            const RowBinding& binding = row_bindings_[i];
            if (!binding.selectable) return;
            selected_key_ = binding.key;
            inherit_mode_ = true;
        });
    }

    selected_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    status_label_ = static_cast<core::UiLabel*>(addChild(std::make_unique<core::UiLabel>("", 12)));
    create_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    create_btn_->setOnClick([this]() { submitCreate(); });
    cancel_btn_ = static_cast<core::UiButton*>(addChild(std::make_unique<core::UiButton>("")));
    cancel_btn_->setOnClick([this]() {
        if (busy()) return;
        ctx_.dialogs.closeActive();
        ctx_.ui.cancelEditing();
    });
}

CreateClassDialogPanel::~CreateClassDialogPanel() {
    if (worker_.joinable()) worker_.join();
}

void CreateClassDialogPanel::prepareOpen() {
    if (busy()) return;
    class_name_edit_.clear();
    search_edit_.clear();
    script_type_ = true;
    inherit_mode_ = true;
    selected_key_.clear();
    if (tree_scroll_view_) tree_scroll_view_->resetScroll();
    stage_ = Stage::Idle;
    status_text_.clear();
    status_is_error_ = false;
    status_is_success_ = false;
}

bool CreateClassDialogPanel::busy() const {
    return stage_ == Stage::WorkingSource || stage_ == Stage::WorkingBuild || stage_ == Stage::WorkingLoad ||
           worker_state_.load() == 1;
}

void CreateClassDialogPanel::rebuildTree() {
    tree_nodes_.clear();
    core::ensureBuiltinActorClasses();

    std::vector<TreeNode> raw;
    for (const core::ActorClassInfo& info : core::listActorClasses()) {
        if (info.source == core::ActorClassSource::PdScript) continue;
        TreeNode node;
        node.key = info.type_key;
        node.label = info.display_name.empty() ? info.type_key : info.display_name;
        node.parent_key = info.base_type_key;
        node.type_key = info.type_key;
        node.cpp_base_name = node.label;
        node.is_script = false;
        raw.push_back(node);
    }

    // Component 家族 C++ 基类：脚本类与 C++ 类均可继承。
    const TreeNode component_node{"cpp_component", "Component", "", "component", "Component", false, true, 0};
    const TreeNode mesh_node{"cpp_static_mesh", "StaticMeshComponent", "cpp_component", "static_mesh",
                             "StaticMeshComponent", false, true, 0};
    const TreeNode collider_node{"cpp_collider", "ColliderComponent", "cpp_component", "collider",
                                 "ColliderComponent", false, true, 0};
    const TreeNode sound_node{"cpp_sound_source", "SoundSourceComponent", "cpp_component", "sound_source",
                              "SoundSourceComponent", false, true, 0};
    raw.push_back(component_node);
    raw.push_back(mesh_node);
    raw.push_back(collider_node);
    raw.push_back(sound_node);

    std::set<std::string> script_names;
    for (const ScriptClassRecord& record : projectScriptClasses()) script_names.insert(record.name);
    for (const ScriptClassRecord& record : projectScriptClasses()) {
        TreeNode node;
        node.key = "script:" + record.name;
        node.label = record.name;
        node.is_script = true;
        node.type_key = record.name;
        node.cpp_base_name = record.name;
        if (record.cpp_derived && !record.placeable) {
            std::string comp_key = componentNodeKey(record.display_parent_key);
            node.parent_key = comp_key.empty() ? "cpp_component" : comp_key;
        } else if (script_names.count(record.display_parent_key)) {
            node.parent_key = "script:" + record.display_parent_key;
        } else if (record.base_name.empty()) {
            node.parent_key.clear();
        } else {
            node.parent_key = record.display_parent_key.empty() ? record.base_name : record.display_parent_key;
        }
        raw.push_back(node);
    }

    std::map<std::string, int> index_by_key;
    for (int i = 0; i < static_cast<int>(raw.size()); ++i) index_by_key[raw[i].key] = i;
    std::map<std::string, std::vector<int>> children;
    std::vector<int> roots;
    for (int i = 0; i < static_cast<int>(raw.size()); ++i) {
        const std::string& parent = raw[static_cast<size_t>(i)].parent_key;
        if (parent.empty() || !index_by_key.count(parent) || parent == raw[static_cast<size_t>(i)].key) {
            roots.push_back(i);
        } else {
            children[parent].push_back(i);
        }
    }
    auto sort_indices = [&raw](std::vector<int>& list) {
        std::sort(list.begin(), list.end(), [&raw](int a, int b) {
            return lowerText(raw[static_cast<size_t>(a)].label) < lowerText(raw[static_cast<size_t>(b)].label);
        });
    };
    sort_indices(roots);
    for (auto& entry : children) sort_indices(entry.second);

    std::set<int> visited;
    auto visit = [&](auto&& self, int index, int depth) -> void {
        if (index < 0 || index >= static_cast<int>(raw.size()) || visited.count(index) || depth > 32) return;
        visited.insert(index);
        TreeNode node = raw[static_cast<size_t>(index)];
        node.depth = depth;
        tree_nodes_.push_back(node);
        auto it = children.find(node.key);
        if (it != children.end()) {
            for (int child : it->second) self(self, child, depth + 1);
        }
    };
    for (int root : roots) visit(visit, root, 0);
    for (int i = 0; i < static_cast<int>(raw.size()); ++i) {
        if (!visited.count(i)) visit(visit, i, 0);
    }
}

std::string CreateClassDialogPanel::selectedBaseName() const {
    if (!inherit_mode_ || selected_key_.empty()) return std::string();
    for (const TreeNode& node : tree_nodes_) {
        if (node.key == selected_key_) return node.is_script ? node.label : node.cpp_base_name;
    }
    return std::string();
}

void CreateClassDialogPanel::refreshSelectedLabel() {}

bool CreateClassDialogPanel::createScriptClass(const std::filesystem::path& project_dir) {
    const std::string script_rel = ctx_.document.project_.scriptDirectory().empty() ? std::string("script")
                                                                           : ctx_.document.project_.scriptDirectory();
    const std::string class_name = trimText(class_name_edit_);
    const std::string base_name = inherit_mode_ ? selectedBaseName() : std::string();
    const std::filesystem::path file =
        project_dir / std::filesystem::u8path(script_rel) / "classes" / std::filesystem::u8path(class_name + ".pdscript");
    std::string content = "# Generated by PD Creator\n";
    content += "package " + core::normalizeScriptPackageName(class_name) + ";\n\n";
    if (!base_name.empty()) {
        content += "class " + class_name + " : " + base_name + " {\n";
    } else {
        content += "class " + class_name + " {\n";
    }
    // 新脚本类默认提供三个基础生命周期函数；继承父类时 init 先调用父类 init。
    content += "    void init() {\n";
    if (!base_name.empty()) content += "        $::init();\n";
    content += "    }\n\n";
    content += "    void destroy() {\n";
    content += "    }\n\n";
    content += "    void onGameStart() {\n";
    content += "    }\n";
    content += "}\n";
    std::string error;
    if (!writeNewFile(file, content, &error)) {
        stage_ = Stage::Failed;
        status_text_ = trf(Str::CreateClassFailed, error.c_str());
        status_is_error_ = true;
        status_is_success_ = false;
        return false;
    }
    return true;
}

bool CreateClassDialogPanel::createCppClassFiles(const std::filesystem::path& project_dir, std::string* out_error) {
    const std::string class_name = trimText(class_name_edit_);
    const std::string type_key = projectTypeKeyFromName(class_name);
    const std::string project_name = ctx_.document.project_.name().empty() ? project_dir.filename().u8string()
                                                                   : ctx_.document.project_.name();
    if (!ensureProjectLayout(project_dir, project_name, out_error)) return false;

    const TreeNode* base_node = nullptr;
    if (inherit_mode_ && !selected_key_.empty()) {
        for (const TreeNode& node : tree_nodes_) {
            if (node.key == selected_key_) {
                base_node = &node;
                break;
            }
        }
    }
    std::string base_type_key = "actor";
    std::string cpp_base = "cec::core::Actor";
    std::string base_include = "scene/ActorClasses.h";
    bool component_base = false;
    if (base_node) {
        if (base_node->is_component) {
            component_base = true;
            base_type_key = base_node->type_key.empty() ? "component" : base_node->type_key;
            cpp_base = "cec::core::" + (base_node->cpp_base_name.empty() ? std::string("Component")
                                                                          : base_node->cpp_base_name);
            if (base_type_key == "static_mesh") {
                base_include = "scene/StaticMeshComponent.h";
            } else if (base_type_key == "collider") {
                base_include = "scene/ColliderComponent.h";
            } else if (base_type_key == "sound_source") {
                base_include = "scene/SoundSourceComponent.h";
            } else {
                base_include = "scene/Component.h";
            }
        } else {
            base_type_key = base_node->type_key.empty() ? "actor" : base_node->type_key;
            if (base_node->type_key == "base_geometry") {
                cpp_base = "cec::core::BaseGeometry";
            } else if (base_node->type_key == "collision_volume") {
                cpp_base = "cec::core::CollisionVolume";
            } else if (base_node->type_key == "audio_source") {
                cpp_base = "cec::core::AudioSource";
            } else if (base_node->type_key == "player_actor") {
                cpp_base = "cec::core::PlayerActor";
            } else if (base_node->type_key == "camera_actor") {
                cpp_base = "cec::core::CameraActor";
            } else if (base_node->type_key == "actor") {
                cpp_base = "cec::core::Actor";
            } else if (const core::ActorClassInfo* info = core::findActorClass(base_node->type_key)) {
                if (info->source == core::ActorClassSource::ProjectCpp) {
                    cpp_base = "cec::project::" + base_node->cpp_base_name;
                    base_include = base_node->cpp_base_name + ".h";
                } else {
                    cpp_base = "cec::core::Actor";
                    base_type_key = "actor";
                }
            } else {
                cpp_base = "cec::core::Actor";
                base_type_key = "actor";
            }
        }
    }

    const std::filesystem::path header_path =
        project_dir / "cpp_source" / "include" / std::filesystem::u8path(class_name + ".h");
    const std::filesystem::path source_path =
        project_dir / "cpp_source" / "src" / std::filesystem::u8path(class_name + ".cpp");
    std::ostringstream header;
    header << "#pragma once\n\n";
    if (component_base) {
        header << "#include \"" << base_include << "\"\n";
    } else {
        header << "#include \"scene/ActorClasses.h\"\n";
        if (base_include != "scene/ActorClasses.h") header << "#include \"" << base_include << "\"\n";
    }
    header << "\n";
    header << "namespace cec {\nnamespace project {\n\n";
    header << "class " << class_name << " : public " << cpp_base << " {\n";
    header << "public:\n";
    header << "    const char* typeKey() const override { return \"" << type_key << "\"; }\n";
    header << "    std::shared_ptr<cec::core::" << (component_base ? "Component" : "Actor")
           << "> clone() const override;\n";
    header << "};\n\n";
    header << "}  // namespace project\n}  // namespace cec\n";

    std::ostringstream source;
    if (!component_base) {
        source << "#include \"project/ProjectClassRegistrar.h\"\n";
    }
    source << "#include \"" << class_name << ".h\"\n\n";
    source << "namespace cec {\nnamespace project {\n\n";
    source << "std::shared_ptr<cec::core::" << (component_base ? "Component" : "Actor") << "> " << class_name
           << "::clone() const {\n";
    source << "    auto copy = std::make_shared<" << class_name << ">();\n";
    source << "    copyBaseInto(*copy);\n";
    if (component_base && base_type_key == "static_mesh") {
        source << "    copy->surface = surface;\n";
        source << "    copy->setMesh(mesh());\n";
    }
    source << "    return copy;\n";
    source << "}\n\n";
    if (!component_base) {
        source << "namespace detail_" << type_key << " {\n";
        source << "static cec::core::project::AutoRegisterActorClass g_register_" << type_key << "(\n";
        source << "    \"" << type_key << "\", \"" << class_name << "\", \"" << base_type_key << "\",\n";
        source << "    []() -> std::shared_ptr<cec::core::Actor> { return std::make_shared<" << class_name
               << ">(); });\n";
        source << "}  // namespace detail_" << type_key << "\n\n";
    }
    source << "}  // namespace project\n}  // namespace cec\n";

    std::string error;
    if (!writeNewFile(header_path, header.str(), &error)) {
        if (out_error) *out_error = error;
        return false;
    }
    if (!writeNewFile(source_path, source.str(), &error)) {
        if (out_error) *out_error = error;
        return false;
    }
    return true;
}

void CreateClassDialogPanel::startBuild(const std::filesystem::path& project_dir) {
    if (worker_.joinable()) worker_.join();
    build_project_dir_ = project_dir;
    build_log_path_ = project_dir / "build" / "class_build.log";
    std::error_code ec;
    std::filesystem::create_directories(build_log_path_.parent_path(), ec);
    {
        std::lock_guard<std::mutex> lock(worker_mutex_);
        worker_error_.clear();
    }
    stage_ = Stage::WorkingBuild;
    status_text_ = tr(Str::CreateClassWorkingBuild);
    status_is_error_ = false;
    status_is_success_ = false;
    worker_state_.store(1);
    const std::filesystem::path bat = project_dir / "InitEnv.bat";
    const std::filesystem::path log_path = build_log_path_;
    worker_ = std::thread([this, bat, log_path]() {
        int code = 1;
        if (std::filesystem::is_regular_file(bat)) {
            const std::wstring command = L"cmd.exe /c \"\"" + bat.wstring() + L"\" build Release > \"" +
                                         log_path.wstring() + L"\" 2>&1\"";
            code = _wsystem(command.c_str());
        }
        std::string error;
        if (code != 0) {
            error = readFileTail(log_path, 1200);
            if (error.empty()) error = "project build failed (exit code " + std::to_string(code) + ")";
        }
        {
            std::lock_guard<std::mutex> lock(worker_mutex_);
            worker_error_ = error;
        }
        worker_state_.store(code == 0 ? 2 : 3);
    });
}

void CreateClassDialogPanel::pollWorker() {
    const int state = worker_state_.load();
    if (state == 1) {
        stage_ = Stage::WorkingBuild;
        status_text_ = tr(Str::CreateClassWorkingBuild);
        status_is_error_ = false;
        status_is_success_ = false;
        return;
    }
    if (state == 2 || state == 3) {
        if (worker_.joinable()) worker_.join();
        worker_state_.store(0);
        if (state == 2) {
            stage_ = Stage::WorkingLoad;
            status_text_ = tr(Str::CreateClassWorkingLoad);
            status_is_error_ = false;
            status_is_success_ = false;
            ctx_.project_workflow.reloadProjectResources();
            stage_ = Stage::Done;
            status_text_ = tr(Str::CreateClassDone);
            status_is_error_ = false;
            status_is_success_ = true;
            ctx_.status.setStatusTransient(tr(Str::CreateClassDone), 3.0f);
            ctx_.dialogs.closeActive();
            ctx_.ui.cancelEditing();
        } else {
            std::string error;
            {
                std::lock_guard<std::mutex> lock(worker_mutex_);
                error = worker_error_;
            }
            if (error.empty()) error = "project build failed";
            stage_ = Stage::Failed;
            status_text_ = trf(Str::CreateClassFailed, error.c_str());
            status_is_error_ = true;
            status_is_success_ = false;
        }
    }
}

void CreateClassDialogPanel::submitCreate() {
    if (busy()) return;
    if (ctx_.document.project_path_.empty()) {
        stage_ = Stage::Failed;
        status_text_ = trf(Str::CreateClassFailed, tr(Str::CreateClassErrNoProject));
        status_is_error_ = true;
        status_is_success_ = false;
        return;
    }
    const std::string class_name = trimText(class_name_edit_);
    if (class_name.empty()) {
        stage_ = Stage::Failed;
        status_text_ = trf(Str::CreateClassFailed, tr(Str::CreateClassErrNameEmpty));
        status_is_error_ = true;
        status_is_success_ = false;
        return;
    }
    if (!validIdentifier(class_name)) {
        stage_ = Stage::Failed;
        status_text_ = trf(Str::CreateClassFailed, tr(Str::CreateClassErrNameInvalid));
        status_is_error_ = true;
        status_is_success_ = false;
        return;
    }
    if (inherit_mode_) {
        bool found = false;
        for (const TreeNode& node : tree_nodes_) {
            if (node.key == selected_key_) {
                found = true;
                if (!script_type_ && node.is_script) {
                    stage_ = Stage::Failed;
                    status_text_ = trf(Str::CreateClassFailed, tr(Str::CreateClassNoScriptBase));
                    status_is_error_ = true;
                    status_is_success_ = false;
                    return;
                }
                break;
            }
        }
        if (!found) {
            stage_ = Stage::Failed;
            status_text_ = trf(Str::CreateClassFailed, tr(Str::CreateClassErrBaseRequired));
            status_is_error_ = true;
            status_is_success_ = false;
            return;
        }
    }
    // 名称/类型键唯一性检查（脚本类类型键=类名，C++ 类类型键=蛇形类名）。
    const std::string type_key = script_type_ ? class_name : projectTypeKeyFromName(class_name);
    bool duplicate = core::findActorClass(type_key) != nullptr || findActorClassByName(class_name) != nullptr;
    if (!duplicate) {
        for (const ScriptClassRecord& record : projectScriptClasses()) {
            if (lowerText(record.name) == lowerText(class_name) ||
                lowerText(projectTypeKeyFromName(record.name)) == lowerText(type_key)) {
                duplicate = true;
                break;
            }
        }
    }
    if (!duplicate) {
        for (const TreeNode& node : tree_nodes_) {
            if (lowerText(node.label) == lowerText(class_name) || lowerText(node.type_key) == lowerText(type_key)) {
                duplicate = true;
                break;
            }
        }
    }
    const std::filesystem::path project_dir = std::filesystem::u8path(ctx_.document.project_path_).parent_path();
    if (duplicate) {
        stage_ = Stage::Failed;
        status_text_ = trf(Str::CreateClassFailed, tr(Str::CreateClassErrDuplicate));
        status_is_error_ = true;
        status_is_success_ = false;
        return;
    }

    stage_ = Stage::WorkingSource;
    status_text_ = tr(Str::CreateClassWorkingSource);
    status_is_error_ = false;
    status_is_success_ = false;

    if (script_type_) {
        if (!createScriptClass(project_dir)) return;
        std::string script_error;
        loadProjectScriptClasses(project_dir, ctx_.document.project_, &script_error);
        std::string material_node_error;
        loadProjectMaterialNodeScripts(project_dir, ctx_.document.project_, &material_node_error);
        if (!script_error.empty()) {
            stage_ = Stage::Failed;
            status_text_ = trf(Str::CreateClassFailed, script_error.c_str());
            status_is_error_ = true;
            status_is_success_ = false;
            return;
        }
        stage_ = Stage::Done;
        status_text_ = tr(Str::CreateClassDone);
        status_is_error_ = false;
        status_is_success_ = true;
        ctx_.status.setStatusTransient(tr(Str::CreateClassDone), 3.0f);
        ctx_.dialogs.closeActive();
        ctx_.ui.cancelEditing();
        return;
    }

    std::string error;
    if (!createCppClassFiles(project_dir, &error)) {
        stage_ = Stage::Failed;
        status_text_ = trf(Str::CreateClassFailed, error.c_str());
        status_is_error_ = true;
        status_is_success_ = false;
        return;
    }
    startBuild(project_dir);
}

void CreateClassDialogPanel::drawSelf(core::Ui& ui) {
    pollWorker();
    rebuildTree();

    setDialogSize(std::min(720, ui.screenWidth() - 16), std::min(640, ui.screenHeight() - 16));
    beginModalFrame(ui);
    const int box_w = frameWidth();
    const int box_h = frameHeight();
    const int bx = frameX();
    const int by = frameY();

    title_label_->setBounds(bx + 24, by + 18, box_w - 48, 0);
    title_label_->setText(tr(Str::CreateClassTitle));
    sep_->setBounds(bx + 24, by + 50, box_w - 48, 1);

    const int label_w = 86;
    const int field_x = bx + 24 + label_w + 6;
    const int field_w = box_w - 48 - label_w - 6;

    name_label_->setBounds(bx + 24, by + 66, label_w, 0);
    name_label_->setText(tr(Str::CreateClassNameLabel));
    name_label_->setColorOverride(true, theme::palette().text_dim);
    name_field_->setBounds(field_x, by + 60, field_w, 26);

    type_label_->setBounds(bx + 24, by + 102, label_w, 0);
    type_label_->setText(tr(Str::CreateClassTypeLabel));
    type_label_->setColorOverride(true, theme::palette().text_dim);
    const int half_w = std::max(120, (field_w - 8) / 2);
    const bool working = busy();
    type_script_btn_->setBounds(field_x, by + 96, half_w, 26);
    type_script_btn_->setLabel(tr(Str::CreateClassScriptType));
    type_script_btn_->setActive(script_type_);
    type_cpp_btn_->setBounds(field_x + half_w + 8, by + 96, half_w, 26);
    type_cpp_btn_->setLabel(tr(Str::CreateClassCppType));
    type_cpp_btn_->setActive(!script_type_);

    source_label_->setBounds(bx + 24, by + 138, label_w, 0);
    source_label_->setText(tr(Str::CreateClassSourceLabel));
    source_label_->setColorOverride(true, theme::palette().text_dim);
    inherit_btn_->setBounds(field_x, by + 132, half_w, 26);
    inherit_btn_->setLabel(tr(Str::CreateClassInherit));
    inherit_btn_->setActive(inherit_mode_);
    scratch_btn_->setBounds(field_x + half_w + 8, by + 132, half_w, 26);
    scratch_btn_->setLabel(tr(Str::CreateClassFromScratch));
    scratch_btn_->setActive(!inherit_mode_);

    search_field_->setBounds(bx + 24, by + 170, box_w - 48, 26);
    if (search_edit_.empty() && !ctx_.ui.isEditingText()) {
        // 搜索框为空时由下方提示标签承担标题说明，无需额外占位控件。
    }

    tree_header_->setBounds(bx + 24, by + 204, box_w - 48, 0);
    tree_header_->setText(tr(Str::CreateClassTreeHeader));
    tree_header_->setColorOverride(true, theme::palette().text_dim);

    const int tree_x = bx + 24;
    const int tree_y = by + 228;
    const int tree_w = box_w - 48;
    const int tree_h = std::max(120, box_h - 228 - 118);
    ui.fill(tree_x, tree_y, tree_w, tree_h, theme::palette().panel_bg);
    ui.stroke(tree_x, tree_y, tree_w, tree_h, theme::palette().panel_border);
    ui.blockRect(tree_x, tree_y, tree_w, tree_h);

    visible_rows_.clear();
    const std::string query = trimText(search_edit_);
    for (const TreeNode& node : tree_nodes_) {
        // 继承关系图只显示当前类类型可继承的类：C++ 类不能继承脚本类。
        if (!script_type_ && node.is_script) continue;
        if (!query.empty() && !containsNoCase(node.label, query) && !containsNoCase(node.type_key, query)) continue;
        RowBinding binding;
        binding.key = node.key;
        binding.is_script = node.is_script;
        binding.is_component = node.is_component;
        binding.type_key = node.type_key;
        binding.cpp_base_name = node.cpp_base_name;
        binding.depth = node.depth;
        binding.selectable = script_type_ ? true : !node.is_script;
        binding.label = std::string(static_cast<size_t>(std::min(node.depth, 12)) * 4, ' ') +
                        node.label + "  [" + tr(node.is_script ? Str::CustomClassKindScript : Str::CustomClassKindCpp) +
                        "]";
        visible_rows_.push_back(std::move(binding));
    }

    const int row_h = 26;
    const int inner_h = std::max(20, tree_h - 8);
    const int total = static_cast<int>(visible_rows_.size());
    if (tree_scroll_view_) {
        tree_scroll_view_->visible = true;
        tree_scroll_view_->setBounds(tree_x + 2, tree_y + 4, tree_w - 4, inner_h);
        tree_scroll_view_->setContentHeight(static_cast<float>(total * row_h));
    }
    const float tree_scroll = tree_scroll_view_ ? tree_scroll_view_->scroll() : 0.0f;
    const int max_draw = std::min(total, kMaxRows);
    for (int i = 0; i < max_draw; ++i) {
        const int ry = tree_y + 4 + i * row_h - static_cast<int>(tree_scroll);
        const RowBinding& binding = visible_rows_[static_cast<size_t>(i)];
        if (ry + row_h <= tree_y + 4 || ry >= tree_y + tree_h - 4) {
            tree_rows_[i]->visible = false;
            row_bindings_[i] = binding;
            continue;
        }
        row_bindings_[i] = binding;
        tree_rows_[i]->visible = true;
        tree_rows_[i]->setBounds(tree_x + 6, ry, tree_w - 12, row_h - 4);
        tree_rows_[i]->setLabel(binding.label);
        tree_rows_[i]->setActive(inherit_mode_ && selected_key_ == binding.key);
    }
    for (int i = max_draw; i < kMaxRows; ++i) tree_rows_[i]->visible = false;

    // 当前选择基类提示。
    std::string selected_text;
    if (!inherit_mode_) {
        selected_text = tr(Str::CreateClassSelectedNone);
    } else {
        bool found = false;
        for (const TreeNode& node : tree_nodes_) {
            if (node.key == selected_key_) {
                selected_text = std::string(tr(Str::CreateClassInherit)) + ": " + node.label + " [" +
                                tr(node.is_script ? Str::CustomClassKindScript : Str::CustomClassKindCpp) + "]";
                found = true;
                break;
            }
        }
        if (!found) selected_text = tr(Str::CreateClassErrBaseRequired);
    }
    selected_label_->setBounds(bx + 24, tree_y + tree_h + 8, box_w - 48, 0);
    selected_label_->setText(selected_text);
    selected_label_->setColorOverride(true, theme::palette().text_dim);

    const int status_y = tree_y + tree_h + 30;
    status_label_->setBounds(bx + 24, status_y, box_w - 48, 0);
    if (!status_text_.empty()) {
        status_label_->setText(status_text_);
        Rgba color = theme::palette().text_dim;
        if (status_is_error_) color = theme::palette().warning;
        else if (status_is_success_) color = theme::palette().accent;
        status_label_->setColorOverride(true, color);
    } else if (script_type_ && inherit_mode_) {
        status_label_->setText(tr(Str::CreateClassReadonlyScriptHint));
        status_label_->setColorOverride(true, theme::palette().text_faint);
    } else {
        status_label_->setText("");
    }

    const int footer_y = by + box_h - 46;
    const int cw = 108;
    cancel_btn_->setBounds(bx + box_w - 24 - cw, footer_y, cw, 30);
    cancel_btn_->setLabel(tr(Str::CreateClassBtnCancel));
    create_btn_->setBounds(bx + box_w - 24 - cw - 116, footer_y, cw, 30);
    create_btn_->setLabel(tr(Str::CreateClassBtnCreate));
    (void)working;
}

void CreateClassDialogPanel::handleModalInput() {
    const core::InputState& input = ctx_.input;
    if (input.key_pressed[VK_ESCAPE] && !ctx_.ui.isEditingText() && !isBusy()) {
        ctx_.ui.cancelEditing();
        ctx_.dialogs.closeActive();
    }
}
}  // namespace editor
}  // namespace cec

#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "ui/UiNode.h"
#include "editor/EditorDialogContext.h"

namespace cec {
namespace core {
class UiScrollView;
}
namespace editor {


// “创建自定义类”模态窗口：选择脚本类/C++ 类、继承已有类或从头开发，展示继承树并支持搜索，
// C++ 类创建后后台自动构建项目运行库并重新加载。
class CreateClassDialogPanel : public core::UiModalPanel {
public:
    explicit CreateClassDialogPanel(EditorDialogContext ctx);
    ~CreateClassDialogPanel() override;

    // 打开前重置输入/状态（不打断正在进行的构建）。
    void prepareOpen();
    bool isBusy() const { return busy(); }
    // 处理模态键盘输入（ESC 且不忙时关闭对话框）。
    void handleModalInput();

protected:
    void drawSelf(core::Ui& ui) override;

private:
    struct TreeNode {
        std::string key;
        std::string label;
        std::string parent_key;
        std::string type_key;
        std::string cpp_base_name;
        bool is_script = false;
        bool is_component = false;
        int depth = 0;
    };

    struct RowBinding {
        std::string key;
        bool selectable = false;
        bool is_script = false;
        bool is_component = false;
        std::string label;
        std::string type_key;
        std::string cpp_base_name;
        int depth = 0;
    };

    void rebuildTree();
    void refreshSelectedLabel();
    void submitCreate();
    bool createScriptClass(const std::filesystem::path& project_dir);
    bool createCppClassFiles(const std::filesystem::path& project_dir, std::string* out_error);
    void startBuild(const std::filesystem::path& project_dir);
    void pollWorker();
    bool busy() const;
    std::string selectedBaseName() const;

    EditorDialogContext ctx_;
    core::UiLabel* title_label_ = nullptr;
    core::UiSeparator* sep_ = nullptr;
    core::UiLabel* name_label_ = nullptr;
    core::UiTextField* name_field_ = nullptr;
    core::UiLabel* type_label_ = nullptr;
    core::UiButton* type_script_btn_ = nullptr;
    core::UiButton* type_cpp_btn_ = nullptr;
    core::UiLabel* source_label_ = nullptr;
    core::UiButton* inherit_btn_ = nullptr;
    core::UiButton* scratch_btn_ = nullptr;
    core::UiTextField* search_field_ = nullptr;
    core::UiLabel* tree_header_ = nullptr;
    core::UiLabel* selected_label_ = nullptr;
    core::UiLabel* status_label_ = nullptr;
    core::UiButton* create_btn_ = nullptr;
    core::UiButton* cancel_btn_ = nullptr;

    static constexpr int kMaxRows = 40;
    core::UiListRow* tree_rows_[kMaxRows] = {};
    RowBinding row_bindings_[kMaxRows];
    std::vector<TreeNode> tree_nodes_;
    std::vector<RowBinding> visible_rows_;
    core::UiScrollView* tree_scroll_view_ = nullptr;

    std::string class_name_edit_;
    std::string search_edit_;
    bool script_type_ = true;
    bool inherit_mode_ = true;
    std::string selected_key_;

    enum class Stage { Idle, WorkingSource, WorkingBuild, WorkingLoad, Done, Failed };
    Stage stage_ = Stage::Idle;
    std::string status_text_;
    bool status_is_error_ = false;
    bool status_is_success_ = false;

    std::thread worker_;
    std::atomic<int> worker_state_{0};  // 0 idle / 1 running / 2 done / 3 failed
    std::string worker_error_;
    std::mutex worker_mutex_;
    std::filesystem::path build_project_dir_;
    std::filesystem::path build_log_path_;
};

}  // namespace editor
}  // namespace cec

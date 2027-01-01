// GUI 子系统入口：双击启动不会弹出控制台窗口。
// 命令行模式（--shot / --bench / --selftest / --help）在需要时挂上父进程控制台或沿用重定向的 stdout。

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>  // CommandLineToArgvW

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <io.h>
#include <fcntl.h>

#include "app/EditorApp.h"
#include "diagnostics/SelfTest.h"

namespace detail_main {

void printUsage() {
    std::printf("PDCreator (based on CreatorEngineCore)\n");
    std::printf("  --shot <file.png>   渲染一帧并输出 PNG 后退出（无窗口模式）\n");
    std::printf("  --width <px>        窗口宽度（默认 1440）\n");
    std::printf("  --height <px>       窗口高度（默认 860）\n");
    std::printf("  --seed <int>        地形随机种子\n");
    std::printf("  --tool <0-2>        启动时激活的面板（0 地形 / 1 行政区 / 2 物体，默认物体）\n");
    std::printf("  --lang <zh|en>      界面语言，默认跟随系统（也可在界面右上角切换 / F2）\n");
    std::printf("  --aa <0|1>          画面抗锯齿（FXAA）开关，默认开启\n");
    std::printf("  --fps <n>           帧率上限，默认 120（软件光栅上限，够快时可跑满）\n");
    std::printf("  --bench <seconds>   取消帧率限制跑指定秒数，输出帧耗时统计（软光栅性能基准）\n");
    std::printf("  --class-editor      启动后直接进入类编辑器工作台（QA/截图用）\n");
    std::printf("  --material-editor   启动后直接进入材质编辑器工作台（QA/截图用）\n");
    std::printf("  --everything-editor 启动后直接进入万物编辑器工作台（QA/截图用）\n");
    std::printf("  --vegetation-browser 启动后直接打开地形面板的植被浏览器（QA/截图用）\n");
    std::printf("  --create-class-dialog 启动后打开“创建自定义类”窗口（QA/截图用）\n");
    std::printf("  --project <path>    启动后打开指定 .stgproj 项目\n");
    std::printf("  --object-category <0-2> 启动时激活的对象分类（0 基础 1 光源 2 自定义）\n");
    std::printf("  --selftest          运行无界面核心自检（地形/行政区/物体/存读档）\n");
}

std::string toUtf8(const wchar_t* wide) {
    if (!wide || !*wide) return std::string();
    int size = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return std::string();
    std::string out(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, &out[0], size, nullptr, nullptr);
    return out;
}

// 兜底：未处理异常时把异常码/地址写进 crash_log.txt。
// 之前一次空指针崩溃只能靠翻 Windows 事件日志 + 反汇编定位，代价太大。
LONG WINAPI crashHandler(EXCEPTION_POINTERS* info) {
    const DWORD code = (info && info->ExceptionRecord) ? info->ExceptionRecord->ExceptionCode : 0;
    const void* address = (info && info->ExceptionRecord) ? info->ExceptionRecord->ExceptionAddress : nullptr;
    FILE* file = nullptr;
    if (fopen_s(&file, "crash_log.txt", "a") == 0 && file) {
        std::fprintf(file, "crash: code=0x%08lX address=%p\n", static_cast<unsigned long>(code), address);
        std::fflush(file);
        std::fclose(file);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

// 打包后的可执行文件同目录会带有 packed_project.txt，指向随包项目文件。
bool loadPackagedProject(const std::string& explicit_project, std::string* out_project) {
    if (!explicit_project.empty() || !out_project) return false;
    wchar_t module_path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, module_path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return false;
    const std::filesystem::path exe_dir = std::filesystem::path(module_path).parent_path();
    const std::filesystem::path config_path = exe_dir / L"packed_project.txt";
    std::ifstream in(config_path, std::ios::binary);
    if (!in.is_open()) return false;
    std::string line;
    if (!std::getline(in, line)) return false;
    if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
        static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
        line.erase(0, 3);
    }
    const size_t first = line.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return false;
    const size_t last = line.find_last_not_of(" \t\r\n");
    line = line.substr(first, last - first + 1);
    if (line.empty()) return false;
    std::filesystem::path project_path = std::filesystem::u8path(line);
    if (project_path.is_relative()) project_path = exe_dir / project_path;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(project_path, ec)) return false;
    *out_project = project_path.u8string();
    return true;
}

// stdout 已被重定向（管道/文件）时保持不动；否则尝试挂到父进程控制台。
void prepareConsole() {
    intptr_t handle = _get_osfhandle(1);
    if (handle != -1 && handle != -2) return;  // 已有有效 stdout
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
    FILE* stream = nullptr;
    freopen_s(&stream, "CONOUT$", "w", stdout);
    freopen_s(&stream, "CONOUT$", "w", stderr);
}

int runEditor(const std::vector<std::string>& args) {
    cec::editor::AppOptions options;
    bool wants_console = false;

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "--selftest") {
            prepareConsole();
            return cec::core::runCoreSelfTest();
        } else if (arg == "--shot" && i + 1 < args.size()) {
            options.screenshot_path = args[++i];
            options.hidden = true;
            wants_console = true;
        } else if (arg == "--width" && i + 1 < args.size()) {
            options.width = std::atoi(args[++i].c_str());
            options.width_explicit = true;
        } else if (arg == "--height" && i + 1 < args.size()) {
            options.height = std::atoi(args[++i].c_str());
            options.height_explicit = true;
        } else if (arg == "--seed" && i + 1 < args.size()) {
            options.seed = std::atoi(args[++i].c_str());
        } else if (arg == "--tool" && i + 1 < args.size()) {
            options.tool = std::atoi(args[++i].c_str());
            options.tool_explicit = true;
        } else if (arg == "--lang" && i + 1 < args.size()) {
            options.lang = cec::editor::parseLanguage(args[++i], "zh");
            options.lang_explicit = true;
        } else if (arg == "--cam" && i + 1 < args.size()) {
            options.camera_distance = static_cast<float>(std::atof(args[++i].c_str()));
        } else if (arg == "--cam-target" && i + 3 < args.size()) {
            options.camera_target[0] = static_cast<float>(std::atof(args[++i].c_str()));
            options.camera_target[1] = static_cast<float>(std::atof(args[++i].c_str()));
            options.camera_target[2] = static_cast<float>(std::atof(args[++i].c_str()));
            options.camera_target_set = true;
        } else if (arg == "--cam-pitch" && i + 1 < args.size()) {
            options.camera_pitch = static_cast<float>(std::atof(args[++i].c_str()));
        } else if (arg == "--ui-gdi") {
            options.ui_gdi = true;
        } else if (arg == "--fps" && i + 1 < args.size()) {
            options.target_fps = static_cast<float>(std::atof(args[++i].c_str()));
        } else if (arg == "--aa" && i + 1 < args.size()) {
            options.antialias = std::atoi(args[++i].c_str());
        } else if (arg == "--bench" && i + 1 < args.size()) {
            options.bench_seconds = static_cast<float>(std::atof(args[++i].c_str()));
            wants_console = true;
        } else if (arg == "--class-editor") {
            options.class_editor = true;
        } else if (arg == "--material-editor") {
            options.material_editor = true;
        } else if (arg == "--everything-editor") {
            options.everything_editor = true;
        } else if (arg == "--vegetation-browser") {
            options.vegetation_browser = true;
        } else if (arg == "--create-class-dialog") {
            options.create_class_dialog = true;
        } else if (arg == "--project" && i + 1 < args.size()) {
            options.project_path = args[++i];
        } else if (arg == "--object-category" && i + 1 < args.size()) {
            options.object_category = std::atoi(args[++i].c_str());
        } else if (arg == "--help" || arg == "-h") {
            prepareConsole();
            printUsage();
            return 0;
        } else {
            prepareConsole();
            std::printf("unknown argument: %s\n", arg.c_str());
            printUsage();
            return 1;
        }
    }

    if (wants_console) prepareConsole();
    if (loadPackagedProject(options.project_path, &options.project_path)) {
        options.packaged = true;
    }

    SetUnhandledExceptionFilter(crashHandler);

    if (options.width < 640) options.width = 640;
    if (options.height < 480) options.height = 480;

    cec::editor::EditorApp app;
    if (app.init(options) != 0) {
        prepareConsole();
        std::printf("editor init failed\n");
        return 1;
    }
    app.run();
    app.destroy();
    return 0;
}

}  // namespace detail_main
using namespace detail_main;

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv_wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    args.reserve(argc > 0 ? static_cast<size_t>(argc - 1) : 0);
    for (int i = 1; i < argc; ++i) args.push_back(toUtf8(argv_wide[i]));
    if (argv_wide) LocalFree(argv_wide);

    return runEditor(args);
}

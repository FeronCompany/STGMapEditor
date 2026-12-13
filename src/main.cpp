// GUI 子系统入口：双击启动不会弹出控制台窗口。
// 命令行模式（--shot / --bench / --selftest / --help）在需要时挂上父进程控制台或沿用重定向的 stdout。

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>  // CommandLineToArgvW

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <io.h>
#include <fcntl.h>

#include "EditorApp.h"
#include "cec/core/SelfTest.h"

namespace {

void printUsage() {
    std::printf("STG Map Editor (CreatorEngineCore demo)\n");
    std::printf("  --shot <file.png>   渲染一帧并输出 PNG 后退出（无窗口模式）\n");
    std::printf("  --width <px>        窗口宽度（默认 1440）\n");
    std::printf("  --height <px>       窗口高度（默认 860）\n");
    std::printf("  --seed <int>        地形随机种子\n");
    std::printf("  --tool <0-3>        启动时激活的工具（0 地形 / 1 行政区 / 2 物体 / 3 光源）\n");
    std::printf("  --lang <zh|en>      界面语言，默认跟随系统（也可在界面右上角切换 / F2）\n");
    std::printf("  --aa <0|1>          画面抗锯齿（FXAA）开关，默认开启\n");
    std::printf("  --fps <n>           帧率上限，默认 120（软件光栅上限，够快时可跑满）\n");
    std::printf("  --bench <seconds>   取消帧率限制跑指定秒数，输出帧耗时统计（软光栅性能基准）\n");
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
        } else if (arg == "--height" && i + 1 < args.size()) {
            options.height = std::atoi(args[++i].c_str());
        } else if (arg == "--seed" && i + 1 < args.size()) {
            options.seed = std::atoi(args[++i].c_str());
        } else if (arg == "--tool" && i + 1 < args.size()) {
            options.tool = std::atoi(args[++i].c_str());
        } else if (arg == "--lang" && i + 1 < args.size()) {
            options.lang = cec::editor::parseLanguage(args[++i], cec::editor::Lang::Zh);
            options.lang_explicit = true;
        } else if (arg == "--fps" && i + 1 < args.size()) {
            options.target_fps = static_cast<float>(std::atof(args[++i].c_str()));
        } else if (arg == "--aa" && i + 1 < args.size()) {
            options.antialias = std::atoi(args[++i].c_str());
        } else if (arg == "--bench" && i + 1 < args.size()) {
            options.bench_seconds = static_cast<float>(std::atof(args[++i].c_str()));
            wants_console = true;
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

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv_wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    args.reserve(argc > 0 ? static_cast<size_t>(argc - 1) : 0);
    for (int i = 1; i < argc; ++i) args.push_back(toUtf8(argv_wide[i]));
    if (argv_wide) LocalFree(argv_wide);

    return runEditor(args);
}

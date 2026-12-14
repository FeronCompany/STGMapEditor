cmake_minimum_required(VERSION 3.21)

project(STGMapEditor
    VERSION 0.1.0
    DESCRIPTION "STG map editor demo built on CreatorEngineCore"
    LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "STGMapEditor 目前仅支持 Windows（Win32 窗口 + GDI 立即模式 UI）。")
endif()

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# 单配置生成器（Ninja / NMake）默认导出 compile_commands.json（含 core/ 引擎源文件），
# 一份 DB 覆盖引擎 + 编辑器全部源码，供 clangd / VS Code C/C++ 扩展做 IntelliSense；
# Visual Studio 生成器不支持该变量。
if(NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "导出 compile_commands.json 供 clangd / VS Code C/C++ 扩展使用" FORCE)
endif()

# 引擎核心随仓库以 core/ 子目录提供，由 add_subdirectory 直接引入。
add_subdirectory(core "${CMAKE_BINARY_DIR}/core")

# WIN32 ⇒ /SUBSYSTEM:WINDOWS + wWinMain：双击启动不弹控制台窗口，
# 命令行模式（--shot/--bench/--selftest）在 main.cpp 里按需挂接控制台。
add_executable(STGMapEditor WIN32
    src/main.cpp
    src/EditorApp.cpp
    src/EditorAppTools.cpp
    src/EditorPanels.cpp
    src/EditorGizmo.cpp
    src/EditorScene.cpp
    src/EditorSections.cpp
    src/I18n.cpp
    src/Ui.cpp
)

target_include_directories(STGMapEditor PRIVATE src)
target_link_libraries(STGMapEditor PRIVATE cec::core)

if(MSVC)
    target_compile_options(STGMapEditor PRIVATE /utf-8 /W3 /MP /EHsc)
    target_compile_definitions(STGMapEditor PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Ninja/NMake 单配置：产物在 build\STGMapEditor.exe（run.bat 与文档沿用此路径）。
# Visual Studio 多配置：CMake 会自动追加 <Config> 子目录，避免 Debug/Release 互相覆盖。
set_target_properties(STGMapEditor PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

# cec_core.dll 必须和编辑器 exe 放在同一目录，Windows 加载器按 exe 所在目录查找 DLL，
# 这样整个目录搬到哪里都能直接运行，不依赖 PATH 或绝对路径。
set_target_properties(cec_core PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
# 自检程序也同样放在根输出目录，保证加载同目录下的 cec_core.dll。
set_target_properties(cec_selftest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

# ---- 打包：安装目录内容（exe + cec_core.dll + 所需 VC 运行时）压成 zip --------
# 生成的压缩包位于 build\dist\STGMapEditor-<version>-win64.zip；
# 解压后得到单一顶层目录，整体移动到任意位置双击 STGMapEditor.exe 即可运行。
install(TARGETS STGMapEditor cec_core
    RUNTIME DESTINATION .
)
# 把 MSVC 运行时 DLL（vcruntime140 / msvcp140 等）一并放进包里，干净机器无需另装 VC Redist。
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ".")
include(InstallRequiredSystemLibraries)

set(CPACK_GENERATOR "ZIP")
set(CPACK_PACKAGE_NAME "STGMapEditor")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "STG map editor")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "STGMapEditor-${PROJECT_VERSION}-win64")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/dist")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
include(CPack)

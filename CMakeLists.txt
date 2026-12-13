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

# CreatorEngineCore 与本仓库同级；分成独立仓库时用 -DCEC_ROOT=<path> 或环境变量 CEC_ROOT 覆盖。
set(CEC_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../CreatorEngineCore" CACHE PATH "CreatorEngineCore 源码根目录")

if(NOT TARGET cec_core)
    if(NOT EXISTS "${CEC_ROOT}/CMakeLists.txt")
        message(FATAL_ERROR
            "找不到 CreatorEngineCore（当前 CEC_ROOT=${CEC_ROOT}）。\n"
            "请用 -DCEC_ROOT=<CreatorEngineCore 路径> 指定，或把两个仓库放在同一父目录。")
    endif()
    add_subdirectory("${CEC_ROOT}" "${CMAKE_BINARY_DIR}/CreatorEngineCore")
endif()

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

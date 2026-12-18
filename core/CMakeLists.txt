cmake_minimum_required(VERSION 3.21)

project(CreatorEngineCore
    VERSION 0.1.0
    DESCRIPTION "STG engine core: terrain / region map / scene / software rasterizer"
    LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "CreatorEngineCore 目前仅支持 Windows（Win32 窗口 + GDI 表面）。")
endif()

# 单配置生成器（Ninja / NMake）下默认 Release，双配置生成器由 --config 决定。
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release RelWithDebInfo MinSizeRel)
endif()

# 单配置生成器（Ninja / NMake）默认导出 compile_commands.json，clangd 与 VS Code C/C++ 扩展靠它做 IntelliSense；
# 多配置生成器（Visual Studio + MSBuild）不支持该变量，走 build-vs.bat 时没有 DB，属预期行为。
if(NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "导出 compile_commands.json 供 clangd / VS Code C/C++ 扩展使用" FORCE)
endif()

# 核心引擎以 DLL 形式交付（头文件 Export.h 内的 CEC_CORE_API 负责导出/导入）。
add_library(cec_core SHARED
    src/concurrency/TaskPool.cpp
    src/input/KeyBindings.cpp
    src/diagnostics/Log.cpp
    src/diagnostics/SelfTest.cpp
    src/script/MapScript.cpp
    src/script/ScriptInterpreter.cpp
    src/script/ScriptParser.cpp
    src/script/ScriptValue.cpp
    src/platform/Window.cpp
    src/render/Camera.cpp
    src/render/Image.cpp
    src/render/Mesh.cpp
    src/render/Rasterizer.cpp
    src/render/RasterizerGpu.cpp
    src/render/GpuProfiler.h
    src/render/SceneRenderer.cpp
    src/render/Sun.cpp
    src/scene/Actor.cpp
    src/scene/Component.cpp
    src/scene/Project.cpp
    src/scene/RegionMap.cpp
    src/scene/StaticMeshComponent.cpp
    src/scene/Terrain.cpp
    src/scene/World.cpp
    src/ui/Ui.cpp
    src/ui/UiNode.cpp
    src/ui/UiScroll.cpp
    src/ui/UiInput.cpp
    src/ui/UiPopups.cpp
    src/ui/UiRenderer.cpp
    src/ui/UiWidgets.cpp
)

add_library(cec::core ALIAS cec_core)

# 构建 DLL 时由导出宏切换成 dllexport；使用方不定义，自动走 dllimport。
target_compile_definitions(cec_core PRIVATE CEC_CORE_EXPORTS)

# 独立构建时 DLL 与自检程序同放 build\bin；被上层 add_subdirectory 引入时由上层改到 exe 同目录。
set_target_properties(cec_core PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

target_include_directories(cec_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_compile_features(cec_core PUBLIC cxx_std_17)

if(MSVC)
    # /utf-8 必须：源码内含中文字符串字面量，缺省代码页会导致歧义甚至 C4819。
    # /EHsc  必须：std::vector / iostream 内部含异常路径，缺失会触发 C4530。
    # /wd4251：DLL 导出类内嵌 std::vector / std::string 时 MSVC 会提示成员未导出，
    # 这些标准库类型由共享 CRT 管理，跨模块使用是安全的；随 PUBLIC 传给使用方一并屏蔽。
    target_compile_options(cec_core PUBLIC /utf-8 /W3 /MP /EHsc /permissive- /wd4251)
    target_compile_definitions(cec_core PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Win32 窗口 + GDI 表面依赖系统库，随目标一起传递给上层，使用方无需重复声明。
target_link_libraries(cec_core PUBLIC user32 gdi32 dwmapi d3d11 dxgi d3dcompiler dwrite imm32)

# 无界面自检（地形/行政区/几何体/存读档），CI 可直接跑：cec_selftest.exe
add_executable(cec_selftest tools/selftest_main.cpp)
target_link_libraries(cec_selftest PRIVATE cec_core)
set_target_properties(cec_selftest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

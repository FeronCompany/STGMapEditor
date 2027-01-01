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
    src/concurrency/Timer.cpp
    src/input/KeyBindings.cpp
    src/diagnostics/Log.cpp
    src/diagnostics/SelfTest.cpp
    src/script/MapScript.cpp
    src/script/ScriptInterpreter.cpp
    src/script/ScriptParser.cpp
    src/script/ScriptValue.cpp
    src/project/ProjectModuleApi.cpp
    src/platform/Window.cpp
    src/render/Camera.cpp
    src/render/GraphicsSettings.cpp
    src/render/Lighting.cpp
    src/render/GpuMaterials.h
    src/render/GpuEffects.h
    src/render/Image.cpp
    src/render/TextureAsset.cpp
    src/render/Material.cpp
    src/render/MaterialClass.cpp
    src/render/MaterialCompiler.cpp
    src/render/MaterialNodeClass.cpp
    src/render/Mesh.cpp
    src/render/MeshAsset.cpp
    src/render/MeshLod.cpp
    src/render/ProceduralObject.cpp
    src/render/StaticMeshAsset.cpp
    src/render/SkeletalMeshAsset.cpp
    src/render/SkeletalAnimationAsset.cpp
    src/render/FbxReader.cpp
    src/render/MeshTopology.cpp
    src/render/GlbReader.cpp
    src/audio/AudioAsset.cpp
    src/audio/SoundSystem.cpp
    src/render/Rasterizer.cpp
    src/render/RasterizerGpu.cpp
    src/render/GpuProfiler.h
    src/render/GpuOutputPass.h
    src/render/ShaderManager.cpp
    src/render/ShaderManager.h
    src/render/ShadowManager.cpp
    src/render/ShadowManager.h
    src/render/SceneRenderer.cpp
    src/render/Sun.cpp
    src/scene/Actor.cpp
    src/scene/ActorClasses.cpp
    src/scene/CameraComponent.cpp
    src/scene/ColliderComponent.cpp
    src/scene/Component.cpp
    src/scene/Project.cpp
    src/scene/RegionMap.cpp
    src/scene/StaticMeshComponent.cpp
    src/scene/SkeletalMeshComponent.cpp
    src/scene/SoundSourceComponent.cpp
    src/scene/Terrain.cpp
    src/scene/TerrainMaterials.cpp
    src/scene/Vegetation.cpp
    src/scene/TileOwnershipIndex.cpp
    src/scene/World.cpp
    src/physics/ColliderBuilder.cpp
    src/physics/ColliderDecomposition.cpp
    src/physics/ColliderShape.cpp
    src/physics/PhysicsWorld.cpp
    src/ui/Ui.cpp
    src/ui/UiNode.cpp
    src/ui/UiScroll.cpp
    src/ui/UiScrollView.cpp
    src/ui/UiInput.cpp
    src/ui/UiPopups.cpp
    src/ui/UiRenderer.cpp
    src/ui/UiWidgets.cpp
)

add_library(cec::core ALIAS cec_core)

# D3D11 使用 DXBC。每个入口独立生成头文件，发布 DLL 无需再携带源文件。
file(GLOB sdk_fxc_dirs "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/*/x64")
list(SORT sdk_fxc_dirs COMPARE NATURAL ORDER DESCENDING)
find_program(CEC_FXC fxc HINTS "$ENV{WindowsSdkVerBinPath}/x64" PATHS ${sdk_fxc_dirs} REQUIRED)
set(shader_dir "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(shader_gen "${CMAKE_CURRENT_BINARY_DIR}/shaders")
file(MAKE_DIRECTORY "${shader_gen}")
set(shader_includes "")
set(shader_entries "")
function(cec_shader file entry profile)
    set(source "${shader_dir}/${file}.hlsl")
    set(deps "${source}" ${ARGN} "${CEC_FXC}")
    set(header "${shader_gen}/${entry}.h")
    add_custom_command(OUTPUT "${header}"
        COMMAND "${CEC_FXC}" /nologo /O3 /T ${profile} /E ${entry} /Vn cec_${entry} /Fh "${header}" "${source}"
        DEPENDS ${deps} VERBATIM COMMENT "HLSL ${file} / ${entry}")
    target_sources(cec_core PRIVATE "${header}")
    set(shader_includes "${shader_includes}#include \"${entry}.h\"\n" PARENT_SCOPE)
    set(shader_entries "${shader_entries}    {\"${file}.hlsl\", \"${entry}\", \"${profile}\", cec_${entry}, sizeof(cec_${entry})},\n" PARENT_SCOPE)
endfunction()
set(common "${shader_dir}/Common.hlsli")
set(shadows "${shader_dir}/Shadows.hlsli" "${shader_dir}/Surface.hlsli" "${shader_dir}/MaterialShading.hlsli")
target_link_libraries(cec_core PRIVATE windowscodecs ole32 windowsapp mfplat mfreadwrite mfuuid xaudio2)
cec_shader(Depth PS_Cutout ps_5_0 ${common})
foreach(entry IN ITEMS Ambient Contact Temporal Display Bloom)
    cec_shader(Effects ${entry} ps_5_0 ${common})
endforeach()
cec_shader(Mesh VS_Mesh vs_5_0 ${common} ${shadows})
cec_shader(Mesh VS_MeshInstanced vs_5_0 ${common} ${shadows})
cec_shader(Mesh PS_Mesh ps_5_0 ${common} ${shadows})
cec_shader(Depth VS_Shadow vs_5_0 ${common})
cec_shader(Depth VS_ShadowInstanced vs_5_0 ${common})
cec_shader(Line VS_Line vs_5_0 ${common})
cec_shader(Line PS_Line ps_5_0 ${common})
cec_shader(Sky VS_Sky vs_5_0 ${common})
cec_shader(Sky PS_Sky ps_5_0 ${common})
cec_shader(Output VS vs_5_0)
cec_shader(Output Copy ps_5_0)
cec_shader(Output Fxaa ps_5_0)
cec_shader(Ui VS_Ui vs_5_0)
cec_shader(Ui PS_Ui ps_5_0)
file(CONFIGURE OUTPUT "${shader_gen}/ShaderPack.inc" CONTENT
    "${shader_includes}\nstatic const Program programs[] = {\n${shader_entries}};\n" @ONLY)
# 运行时编译材质像素着色器的公共预置头（拼接公共 HLSL 并去掉 #include）。
set(material_prelude "${shader_gen}/MaterialPrelude.inc")
add_custom_command(OUTPUT "${material_prelude}" "${shader_gen}/MaterialPreludeKey.inc"
    COMMAND "${CMAKE_COMMAND}" "-DSHADER_DIR=${shader_dir}" "-DOUTPUT=${material_prelude}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenMaterialPrelude.cmake"
    DEPENDS "${shader_dir}/Common.hlsli" "${shader_dir}/Shadows.hlsli" "${shader_dir}/Surface.hlsli"
            "${shader_dir}/MaterialShading.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenMaterialPrelude.cmake"
    VERBATIM COMMENT "Generating material shader prelude")
target_sources(cec_core PRIVATE "${material_prelude}" "${shader_gen}/MaterialPreludeKey.inc")
target_include_directories(cec_core PRIVATE "${shader_gen}" "${CMAKE_CURRENT_SOURCE_DIR}/src")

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

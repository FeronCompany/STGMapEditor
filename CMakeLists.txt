cmake_minimum_required(VERSION 3.21)

project(STGMapEditor
    VERSION 0.1.0
    DESCRIPTION "PDCreator map editor built on CreatorEngineCore"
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

# 内核 SDK 统一输出：头文件 + 导入库 + 运行时 DLL，供项目侧只依赖该目录。
set(CEC_SDK_OUTPUT_DIR "E:/WorldCreator/pdcreator_lib" CACHE PATH "Directory where the core SDK is exported")
add_custom_target(cec_sdk ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CEC_SDK_OUTPUT_DIR}/include"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CEC_SDK_OUTPUT_DIR}/lib"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CEC_SDK_OUTPUT_DIR}/bin"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/core/include" "${CEC_SDK_OUTPUT_DIR}/include"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_LINKER_FILE:cec_core>" "${CEC_SDK_OUTPUT_DIR}/lib/cec_core.lib"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:cec_core>" "${CEC_SDK_OUTPUT_DIR}/bin/cec_core.dll"
    DEPENDS cec_core
    COMMENT "Exporting core SDK to ${CEC_SDK_OUTPUT_DIR}"
)

# 编辑器主体源码：除入口与资源外，供主程序与无窗口编辑器测试共用。
set(STG_EDITOR_CORE_SOURCES
    src/app/EditorApp.cpp
    src/app/EditorFormat.cpp
    src/app/KeyBindings.cpp
    src/editor/EditorActors.cpp
    src/editor/ProjectModule.cpp
    src/editor/ProjectScaffold.cpp
    src/editor/PdClassStore.cpp
    src/editor/EditorCamera.cpp
    src/editor/EditorDocument.cpp
    src/editor/EditorHistory.cpp
    src/editor/ProjectWorkflow.cpp
    src/editor/EditorInputRouter.cpp
    src/editor/EditorPreferences.cpp
    src/editor/EditorSession.cpp
    src/editor/PlayerController.cpp
    src/editor/EditorStatus.cpp
    src/editor/ObjectEditCommands.cpp
    src/editor/RegionEditCommands.cpp
    src/editor/AssetThumbnailService.cpp
    src/editor/InteractionController.cpp
    src/editor/MaterialService.cpp
    src/editor/TextureService.cpp
    src/editor/MeshService.cpp
    src/editor/AudioService.cpp
    src/editor/AudioPlayer.cpp
    src/editor/SunSkyController.cpp
    src/editor/TransformGizmo.cpp
    src/editor/EditorContext.cpp
    src/editor/EditorViewContext.cpp
    src/editor/EditorParamContext.cpp
    src/editor/EditorDialogContext.cpp
    src/editor/EditorLeftSectionContext.cpp
    src/editor/EditorShellContext.cpp
    src/editor/EditorSidebarContext.cpp
    src/editor/EditorDockContext.cpp
    src/editor/EditorCanvasContext.cpp
    src/editor/EditorDiagnostics.cpp
    src/editor/PlacementController.cpp
    src/editor/ScenePicker.cpp
    src/editor/ViewportGizmoOverlay.cpp
    src/editor/ViewportOverlayRenderer.cpp
    src/editor/ViewportGrid.cpp
    src/panels/EditorSectionShared.cpp
    src/panels/TerrainSectionPanel.cpp
    src/panels/VegetationBrowserView.cpp
    src/panels/RegionSectionPanel.cpp
    src/panels/ObjectSectionPanel.cpp
    src/panels/ParamPanel.cpp
    src/panels/ObjectParamView.cpp
    src/panels/ObjectBaseParamView.cpp
    src/panels/ObjectPhysicsParamView.cpp
    src/panels/ComponentParamView.cpp
    src/panels/RegionParamView.cpp
    src/panels/LightSectionPanel.cpp
    src/panels/RightPanelPanel.cpp
    src/panels/MapOverviewPanel.cpp
    src/panels/ObjectListPanel.cpp
    src/panels/RegionListPanel.cpp
    src/panels/TopBarPanel.cpp
    src/panels/WorkbenchTabBarPanel.cpp
    src/panels/BottomBarPanel.cpp
    src/panels/CanvasOverlayPanel.cpp
    src/panels/LeftDockPanel.cpp
    src/panels/DialogPanels.cpp
    src/panels/AudioPlayerPanel.cpp
    src/panels/CreateClassPanel.cpp
    src/panels/TextureBrowserView.cpp
    src/panels/AudioBrowserView.cpp
    src/panels/AssetBrowserWidgets.cpp
    src/panels/MeshBrowserView.cpp
    src/panels/SkeletalMeshBrowserView.cpp
    src/panels/AnimationBrowserView.cpp
    src/panels/MaterialBrowserView.cpp
    src/panels/MaterialInstanceBrowserView.cpp
    src/panels/CustomNodeBrowserView.cpp
    src/panels/MaterialBrowserPanel.cpp
    src/workbench/MainWorkbench.cpp
    src/workbench/ClassEditorWorkbench.cpp
    src/workbench/ClassEditorViews.cpp
src/workbench/MaterialEditorWorkbench.cpp
src/workbench/MaterialEditorViews.cpp
src/workbench/TextureEditorSession.cpp
src/workbench/TextureEditorWorkbench.cpp
src/workbench/TextureEditorViews.cpp
src/workbench/AudioEditorSession.cpp
src/workbench/AudioEditorWorkbench.cpp
src/workbench/AudioEditorViews.cpp
src/workbench/EverythingEditorSession.cpp
src/workbench/EverythingEditorWorkbench.cpp
src/workbench/EverythingEditorViews.cpp
src/workbench/StaticMeshEditorSession.cpp
src/workbench/StaticMeshEditorWorkbench.cpp
src/workbench/StaticMeshEditorViews.cpp
    src/workbench/WorkbenchHost.cpp
    src/workbench/DialogRouter.cpp
    src/workbench/ViewportCameraController.cpp
    src/ui/Theme.cpp
    src/ui/Logo.cpp
    src/ui/ViewportWidgets.cpp
    src/i18n/I18n.cpp
)

add_library(stg_editor_core STATIC ${STG_EDITOR_CORE_SOURCES})
target_include_directories(stg_editor_core PUBLIC src)
target_link_libraries(stg_editor_core PUBLIC cec::core comdlg32 shell32 ole32 uuid xaudio2)
if(MSVC)
    target_compile_options(stg_editor_core PRIVATE /utf-8 /W3 /MP /EHsc)
    target_compile_definitions(stg_editor_core PRIVATE _CRT_SECURE_NO_WARNINGS STG_VERSION="${PROJECT_VERSION}")
endif()

# WIN32 ⇒ /SUBSYSTEM:WINDOWS + wWinMain：双击启动不弹控制台窗口，
# 命令行模式（--shot/--bench/--selftest）在 main.cpp 里按需挂接控制台。
add_executable(STGMapEditor WIN32
    src/app/main.cpp
    assets/app.rc
)

target_include_directories(STGMapEditor PRIVATE src assets)
target_link_libraries(STGMapEditor PRIVATE stg_editor_core)
add_dependencies(STGMapEditor cec_sdk)

if(MSVC)
    target_compile_options(STGMapEditor PRIVATE /utf-8 /W3 /MP /EHsc)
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

# 独立项目运行时：不包含编辑器界面，启动后读取随包配置并自动进入默认场景游玩。
add_executable(StgRuntime WIN32
    src/runtime/GameRuntime.cpp
    src/editor/ProjectModule.cpp
    src/editor/PlayerController.cpp
)
target_include_directories(StgRuntime PRIVATE src)
target_link_libraries(StgRuntime PRIVATE cec::core)
add_dependencies(StgRuntime cec_sdk)
if(MSVC)
    target_compile_options(StgRuntime PRIVATE /utf-8 /W3 /MP /EHsc)
    target_compile_definitions(StgRuntime PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
set_target_properties(StgRuntime PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

# Local dev signing: after tools\sign-dev.ps1 -Setup has installed the current-user
# self-signed certificate, sign linked executables so Windows shows a publisher.
# Without the certificate the script prints a notice and exits without changing the build.
find_program(STG_DEV_SIGN_POWERSHELL NAMES powershell HINTS "$ENV{SystemRoot}/System32/WindowsPowerShell/v1.0")
if(STG_DEV_SIGN_POWERSHELL)
    foreach(stg_sign_target STGMapEditor StgRuntime)
        add_custom_command(TARGET ${stg_sign_target} POST_BUILD
            COMMAND "${STG_DEV_SIGN_POWERSHELL}" -NoProfile -ExecutionPolicy Bypass
                    -File "${CMAKE_CURRENT_SOURCE_DIR}/tools/sign-dev.ps1"
                    -Path "$<TARGET_FILE_DIR:${stg_sign_target}>"
                    -Only "$<TARGET_FILE_NAME:${stg_sign_target}>"
            COMMENT "Applying local dev signature to ${stg_sign_target}"
            VERBATIM
        )
    endforeach()
endif()

# GPU 回归使用编辑器相机与共用渲染入口，不随编辑器发布。
include(CTest)
if(BUILD_TESTING)
    add_executable(stg_render_check tests/RenderCheck.cpp src/editor/EditorCamera.cpp)
    target_include_directories(stg_render_check PRIVATE src)
    target_link_libraries(stg_render_check PRIVATE cec::core)
    set_target_properties(stg_render_check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    add_test(NAME render_d3d11 COMMAND stg_render_check)
    # 无窗口物理场景验证：加载地图并推进物理，打印动态物体轨迹。
    add_executable(stg_physics_check tests/PhysicsCheck.cpp)
    target_link_libraries(stg_physics_check PRIVATE cec::core)
    set_target_properties(stg_physics_check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    add_executable(stg_editor_logic_check tests/EditorLogicCheck.cpp src/editor/PlayerController.cpp src/editor/ProjectModule.cpp
        src/editor/EditorCamera.cpp)
    target_include_directories(stg_editor_logic_check PRIVATE src)
    target_link_libraries(stg_editor_logic_check PRIVATE cec::core)
    set_target_properties(stg_editor_logic_check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    add_test(NAME editor_logic COMMAND stg_editor_logic_check)
    # 无窗口 UI 节点验证：裁剪命中、裁剪栈与布局遍历。
    add_executable(stg_ui_node_check tests/UiNodeCheck.cpp)
    target_include_directories(stg_ui_node_check PRIVATE src)
    target_link_libraries(stg_ui_node_check PRIVATE cec::core)
    set_target_properties(stg_ui_node_check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    add_test(NAME ui_node COMMAND stg_ui_node_check)
    # 工作台宿主抽象接口验证：经 IWorkbenchHost / IWorkbenchRuntime 调用宿主行为。
    add_executable(stg_workbench_host_check tests/WorkbenchHostCheck.cpp)
    target_link_libraries(stg_workbench_host_check PRIVATE stg_editor_core)
    set_target_properties(stg_workbench_host_check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    add_test(NAME workbench_host COMMAND stg_workbench_host_check)
    # 统一资产格式验证：.pdmesh / .pdaudio 读写、GLB 转换与 WAV 解码。
    add_executable(stg_asset_format_check tests/AssetFormatCheck.cpp)
    target_link_libraries(stg_asset_format_check PRIVATE cec::core)
    set_target_properties(stg_asset_format_check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    add_test(NAME asset_formats COMMAND stg_asset_format_check)
    set(bad_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/tests/invalid_shaders")
    configure_file(core/shaders/Output.hlsl "${bad_shader_dir}/Output.hlsl" COPYONLY)
    file(GENERATE OUTPUT "${bad_shader_dir}/Mesh.hlsl" CONTENT "#error expected_shader_reload_failure\n")
    add_test(NAME render_shader_reload COMMAND stg_render_check --shader-check
        "${CMAKE_CURRENT_SOURCE_DIR}/core/shaders" "${bad_shader_dir}")
    set_tests_properties(render_d3d11 render_shader_reload PROPERTIES LABELS "gpu" TIMEOUT 180)
endif()

# 默认主题配置随程序一起输出；主题以配置文件为插件，运行时可继续向 themes/ 目录增删。
set(STG_DEFAULT_THEME_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/themes/dark.theme"
    "${CMAKE_CURRENT_SOURCE_DIR}/themes/light.theme"
)
add_custom_target(STGMapEditorThemes ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:STGMapEditor>/themes"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${STG_DEFAULT_THEME_FILES}
            "$<TARGET_FILE_DIR:STGMapEditor>/themes/"
    DEPENDS ${STG_DEFAULT_THEME_FILES}
    COMMENT "Copying default theme configs"
)
add_dependencies(STGMapEditor STGMapEditorThemes)

# 默认语言配置随程序输出；运行时可继续向 locales/ 目录添加其他语言文件。
set(STG_DEFAULT_LOCALE_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/locales/zh.lang"
    "${CMAKE_CURRENT_SOURCE_DIR}/locales/en.lang"
)
add_custom_target(STGMapEditorLocales ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:STGMapEditor>/locales"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${STG_DEFAULT_LOCALE_FILES}
            "$<TARGET_FILE_DIR:STGMapEditor>/locales/"
    DEPENDS ${STG_DEFAULT_LOCALE_FILES}
    COMMENT "Copying default locale configs"
)
add_dependencies(STGMapEditor STGMapEditorLocales)
# 自检程序也同样放在根输出目录，保证加载同目录下的 cec_core.dll。
set_target_properties(cec_selftest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

# ---- 打包：安装目录内容（exe + cec_core.dll + 所需 VC 运行时）压成 zip --------
# 生成的压缩包位于 build\dist\STGMapEditor-<version>-win64.zip；
# 解压后得到单一顶层目录，整体移动到任意位置双击 STGMapEditor.exe 即可运行。
install(TARGETS STGMapEditor StgRuntime cec_core
    RUNTIME DESTINATION .
)
# 发布包只打包默认的深浅两套主题与中英文语言配置，运行时仍可从对应目录加载额外配置。
install(FILES ${STG_DEFAULT_THEME_FILES} DESTINATION themes)
install(FILES ${STG_DEFAULT_LOCALE_FILES} DESTINATION locales)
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

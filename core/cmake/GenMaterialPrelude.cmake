# 生成运行时编译材质像素着色器使用的公共预置头（去掉 #include，随 DLL 内嵌）。
# 调用方式：cmake -DSHADER_DIR=<dir> -DOUTPUT=<file> -P GenMaterialPrelude.cmake
if(NOT DEFINED SHADER_DIR OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "SHADER_DIR and OUTPUT are required")
endif()
set(content "")
foreach(name Common.hlsli Shadows.hlsli Surface.hlsli MaterialShading.hlsli)
    file(READ "${SHADER_DIR}/${name}" part)
    string(APPEND content "${part}\n")
endforeach()
string(REGEX REPLACE "#include[^\n]*\n" "" content "${content}")
file(WRITE "${OUTPUT}"
"// Generated material shader prelude. Do not edit.\nstatic const char kMaterialPrelude[] = R\"MATPRELUDE(\n${content}\n)MATPRELUDE\";\n")

#pragma once

// 动态库导出宏：构建 cec_core DLL 时由 CMake 定义 CEC_CORE_EXPORTS，
// 使用方（STGMapEditor / STFY / cec_selftest）不定义，自动走 dllimport。

#if defined(_WIN32)
#  if defined(CEC_CORE_EXPORTS)
#    define CEC_CORE_API __declspec(dllexport)
#  else
#    define CEC_CORE_API __declspec(dllimport)
#  endif
#else
#  define CEC_CORE_API __attribute__((visibility("default")))
#endif

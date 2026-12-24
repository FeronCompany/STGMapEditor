#pragma once

#include "render/MeshAsset.h"

namespace cec {
namespace core {

// 解码静态 GLB 的当前场景，不发布未校验的资源版本。
CEC_CORE_API bool readStaticGlb(const std::string& path, MeshAsset* out, std::string* error);

}  // namespace core
}  // namespace cec

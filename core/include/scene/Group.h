#pragma once

#include <string>

#include "Export.h"
#include "math/Math.h"

namespace cec {
namespace core {

// 编辑器分组：Actor 与行政区共享同一套组，用于判定归属（例如同组省份合并为国家级边界）。
struct CEC_CORE_API GroupInfo {
    int id = 0;
    std::string name;
    Vec3 color = Vec3(1.0f);
};

}  // namespace core
}  // namespace cec

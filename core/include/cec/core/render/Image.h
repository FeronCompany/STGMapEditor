#pragma once

#include <string>

#include "cec/core/Export.h"

namespace cec {
namespace core {

// Dependency free PNG writer (RGB8, deflate "stored" blocks) used by headless screenshot mode.
CEC_CORE_API int writePngBgra(const std::string& path, const unsigned char* bgra, int width, int height);

}  // namespace core
}  // namespace cec

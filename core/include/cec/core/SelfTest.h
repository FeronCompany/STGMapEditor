#pragma once

#include "cec/core/Export.h"

namespace cec {
namespace core {

// Headless smoke test for the editable document (terrain sculpt, region paint, objects, save/load).
// Returns 0 when every check passes, otherwise the number of failed checks.
CEC_CORE_API int runCoreSelfTest();

}  // namespace core
}  // namespace cec

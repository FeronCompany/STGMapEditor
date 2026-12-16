#include "app/EditorFormat.h"

#include <cstdarg>
#include <cstdio>

namespace cec {
namespace editor {

std::string formatString(const char* fmt, ...) {
    char buffer[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    return std::string(buffer);
}

void textf(Ui& ui, int x, int y, Rgba color, int size, const char* fmt, ...) {
    char buffer[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    ui.text(x, y, buffer, color, size);
}

}  // namespace editor
}  // namespace cec

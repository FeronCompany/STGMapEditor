#include "cec/core/diagnostics/Log.h"

#include <cstdarg>
#include <ctime>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace cec {
namespace core {

Logger& Logger::instance() {
    static Logger logger;
    return logger;
}

void Logger::setLogFile(const std::string& path) {
    if (file_) {
        std::fclose(file_);
        file_ = nullptr;
    }
    if (!path.empty()) {
        fopen_s(&file_, path.c_str(), "w");
    }
}

void Logger::writeLine(const char* level_name, const char* scope, const std::string& message, bool to_file) {
    char stamp[32] = {0};
    std::time_t now = std::time(nullptr);
    std::tm local_tm{};
    localtime_s(&local_tm, &now);
    std::snprintf(stamp, sizeof(stamp), "%02d:%02d:%02d", local_tm.tm_hour, local_tm.tm_min, local_tm.tm_sec);

    std::string line = std::string("[") + stamp + "][" + level_name + "][" + scope + "] " + message;

#ifdef _WIN32
    std::string console_line = line + "\n";
    OutputDebugStringA(console_line.c_str());
    if (::IsDebuggerPresent() == FALSE) {
        std::fwrite(console_line.c_str(), 1, console_line.size(), stdout);
    }
#else
    std::fprintf(stdout, "%s\n", line.c_str());
#endif

    if (to_file && file_) {
        std::fprintf(file_, "%s\n", line.c_str());
        std::fflush(file_);
    }
}

void Logger::log(LogLevel level, const char* scope, const std::string& message) {
    static const char* kNames[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    writeLine(kNames[static_cast<int>(level)], scope, message, true);
}

void Logger::logScreenOnly(LogLevel level, const char* scope, const std::string& message) {
    static const char* kNames[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    writeLine(kNames[static_cast<int>(level)], scope, message, false);
}

}  // namespace core
}  // namespace cec

#pragma once

#include <string>
#include <sstream>
#include <cstdio>

#include "cec/core/Export.h"

namespace cec {
namespace core {

// Minimal fmt-like formatter: supports "{}" placeholders only.
void formatAppend(std::ostringstream& os, const char* fmt);

template <typename T, typename... Rest>
void formatAppend(std::ostringstream& os, const char* fmt, const T& first, const Rest&... rest);

inline void appendLiteralUntilPlaceholder(std::ostringstream& os, const char*& p) {
    while (*p) {
        if (p[0] == '{' && p[1] == '}') {
            p += 2;
            return;
        }
        if (p[0] == '{' && p[1] == '{') {
            os << '{';
            p += 2;
            continue;
        }
        os << *p;
        ++p;
    }
}

inline void formatAppend(std::ostringstream& os, const char* fmt) { os << fmt; }

template <typename T, typename... Rest>
void formatAppend(std::ostringstream& os, const char* fmt, const T& first, const Rest&... rest) {
    const char* p = fmt;
    appendLiteralUntilPlaceholder(os, p);
    os << first;
    formatAppend(os, p, rest...);
}

template <typename... Args>
std::string format(const char* fmt, const Args&... args) {
    std::ostringstream os;
    formatAppend(os, fmt, args...);
    return os.str();
}

enum class LogLevel { Debug = 0, Info, Warn, Error };

// A very small logger: console/file sinks are pluggable, the macros below keep call sites short.
class CEC_CORE_API Logger {
public:
    static Logger& instance();

    void setLogFile(const std::string& path);
    void log(LogLevel level, const char* scope, const std::string& message);
    void logScreenOnly(LogLevel level, const char* scope, const std::string& message);

private:
    Logger() = default;
    void writeLine(const char* level_name, const char* scope, const std::string& message, bool to_file);

    FILE* file_ = nullptr;
};

}  // namespace core
}  // namespace cec

#define CEC_LOG_SCREEN(level, ...)                                                        \
    do {                                                                                  \
        ::cec::core::Logger::instance().logScreenOnly(level, __FUNCTION__,                \
                                                     ::cec::core::format(__VA_ARGS__));   \
    } while (0)

#define CEC_LOG_BOTH(level, ...)                                                          \
    do {                                                                                  \
        ::cec::core::Logger::instance().log(level, __FUNCTION__,                          \
                                            ::cec::core::format(__VA_ARGS__));            \
    } while (0)

#define LOG_SCREEN_DEBUG(...) CEC_LOG_SCREEN(::cec::core::LogLevel::Debug, __VA_ARGS__)
#define LOG_SCREEN_INFO(...) CEC_LOG_SCREEN(::cec::core::LogLevel::Info, __VA_ARGS__)
#define LOG_SCREEN_WARN(...) CEC_LOG_SCREEN(::cec::core::LogLevel::Warn, __VA_ARGS__)
#define LOG_SCREEN_ERROR(...) CEC_LOG_SCREEN(::cec::core::LogLevel::Error, __VA_ARGS__)

#define LOG_FILE_DEBUG(...) CEC_LOG_BOTH(::cec::core::LogLevel::Debug, __VA_ARGS__)
#define LOG_FILE_INFO(...) CEC_LOG_BOTH(::cec::core::LogLevel::Info, __VA_ARGS__)
#define LOG_FILE_WARN(...) CEC_LOG_BOTH(::cec::core::LogLevel::Warn, __VA_ARGS__)
#define LOG_FILE_ERROR(...) CEC_LOG_BOTH(::cec::core::LogLevel::Error, __VA_ARGS__)

#pragma once

#include <string>

#include "concurrency/Timer.h"

namespace cec {
namespace editor {

// 状态栏文本与临时提示定时器。
class EditorStatus {
public:
    std::string status_;
    core::TimerId status_timer_id_ = 0;

    void cancelStatusTimer();
    void setStatus(const std::string& message);
    void setStatusTransient(const std::string& message, float seconds = 3.0f);
};

}  // namespace editor
}  // namespace cec
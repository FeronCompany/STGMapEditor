#include "editor/EditorStatus.h"

#include <algorithm>

#include "i18n/I18n.h"

namespace cec {
namespace editor {

void EditorStatus::cancelStatusTimer() {
    if (status_timer_id_ == 0) return;
    core::Timer::instance().cancel(status_timer_id_);
    status_timer_id_ = 0;
}

void EditorStatus::setStatus(const std::string& message) {
    cancelStatusTimer();
    status_ = message;
}

void EditorStatus::setStatusTransient(const std::string& message, float seconds) {
    cancelStatusTimer();
    status_ = message;
    const double delay_seconds = std::max(0.05f, seconds);
    status_timer_id_ = core::Timer::instance().delay(delay_seconds, [this]() {
        status_timer_id_ = 0;
        status_ = tr(Str::StatusReady);
    });
}

}  // namespace editor
}  // namespace cec
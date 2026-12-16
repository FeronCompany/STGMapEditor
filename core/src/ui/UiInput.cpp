#include "cec/core/ui/Ui.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace cec {
namespace core {

bool Ui::numberField(int id, int x, int y, int w, float* value, float lo, float hi, const char* suffix) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + 18;
    blockRect(x, y, w, 18);

    bool changed = false;
    auto commit = [&]() {
        if (edit_len_ > 0) {
            float parsed = static_cast<float>(std::atof(edit_text_));
            parsed = std::clamp(parsed, lo, hi);
            if (parsed != *value) {
                *value = parsed;
                changed = true;
            }
        }
        edit_id_ = 0;
    };

    if (inside && press_) {
        if (edit_id_ == id) {
            edit_cursor_ = edit_len_;
            edit_fresh_ = true;
        } else if (edit_id_ == 0) {
            edit_id_ = id;
            edit_fresh_ = true;
            std::snprintf(edit_text_, sizeof(edit_text_), "%.2f", static_cast<double>(*value));
            edit_len_ = static_cast<int>(std::strlen(edit_text_));
            edit_cursor_ = edit_len_;
        } else {
            pending_focus_id_ = id;
            std::snprintf(pending_text_, sizeof(pending_text_), "%.2f", static_cast<double>(*value));
            pending_len_ = static_cast<int>(std::strlen(pending_text_));
        }
    } else if (press_ && edit_id_ == id && !inside) {
        commit();
    }

    if (edit_id_ == id) {
        if (edit_cursor_ > edit_len_) edit_cursor_ = edit_len_;
        if (edit_cursor_ < 0) edit_cursor_ = 0;
        for (int i = 0; i < typed_count_; ++i) {
            char c = typed_[i];
            bool ok = (c >= '0' && c <= '9') || c == '.' || c == '-';
            if (!ok) continue;
            if (edit_fresh_) {
                edit_text_[0] = 0;
                edit_len_ = 0;
                edit_cursor_ = 0;
                edit_fresh_ = false;
            }
            if (c == '-' && edit_cursor_ != 0) continue;
            if (c == '.' && std::strchr(edit_text_, '.') != nullptr) continue;
            if (edit_len_ < static_cast<int>(sizeof(edit_text_)) - 1) {
                std::memmove(&edit_text_[edit_cursor_ + 1], &edit_text_[edit_cursor_],
                             static_cast<size_t>(edit_len_ - edit_cursor_) + 1);
                edit_text_[edit_cursor_] = c;
                ++edit_len_;
                ++edit_cursor_;
            }
        }
        if (key_left_ && edit_cursor_ > 0) {
            --edit_cursor_;
            edit_fresh_ = false;
        }
        if (key_right_ && edit_cursor_ < edit_len_) {
            ++edit_cursor_;
            edit_fresh_ = false;
        }
        if (key_home_) {
            edit_cursor_ = 0;
            edit_fresh_ = false;
        }
        if (key_end_) {
            edit_cursor_ = edit_len_;
            edit_fresh_ = false;
        }
        if (key_backspace_ && edit_cursor_ > 0) {
            std::memmove(&edit_text_[edit_cursor_ - 1], &edit_text_[edit_cursor_],
                         static_cast<size_t>(edit_len_ - edit_cursor_) + 1);
            --edit_cursor_;
            --edit_len_;
            edit_fresh_ = false;
        }
        if (key_delete_ && edit_cursor_ < edit_len_) {
            std::memmove(&edit_text_[edit_cursor_], &edit_text_[edit_cursor_ + 1],
                         static_cast<size_t>(edit_len_ - edit_cursor_));
            --edit_len_;
            edit_fresh_ = false;
        }
        if (key_return_) commit();
        if (key_escape_) edit_id_ = 0;
    }

    const bool focused = (edit_id_ == id);
    fill(x, y, w, 18, focused ? style().input_bg_focus : style().input_bg);
    stroke(x, y, w, 18, focused ? style().accent : style().button_border);

    char buffer[48];
    if (!focused) {
        std::snprintf(buffer, sizeof(buffer), "%.2f%s", static_cast<double>(*value), suffix ? suffix : "");
    } else {
        std::snprintf(buffer, sizeof(buffer), "%s%s", edit_text_, suffix ? suffix : "");
    }
    int text_w = textWidth(buffer, 12);
    const int text_x = x + w - text_w - 6;
    text(text_x, y + 1, buffer, style().text, 12);
    if (focused) {
        char prefix[32];
        const int cursor = std::clamp(edit_cursor_, 0, edit_len_);
        std::memcpy(prefix, edit_text_, static_cast<size_t>(cursor));
        prefix[cursor] = 0;
        const int caret_x = text_x + textWidth(prefix, 12);
        fill(caret_x, y + 3, 1, 12, style().caret);
        setImeAnchor(caret_x, y + 3, 12);
    }
    if (inside) setCursorHand(true);
    return changed;
}

bool Ui::textField(int id, int x, int y, int w, int h, std::string* out_text) {
    const bool inside = mouse_.x >= x && mouse_.y >= y && mouse_.x < x + w && mouse_.y < y + h;
    blockRect(x, y, w, h);

    bool changed = false;
    auto commit = [&]() {
        if (out_text && text_edit_len_ > 0) {
            std::string next(text_edit_, static_cast<size_t>(text_edit_len_));
            if (next != *out_text) {
                *out_text = next;
                changed = true;
            }
        }
        text_id_ = 0;
    };
    auto cursorForX = [&](const char* text, int len, int click_x) {
        // 将鼠标点击位置映射到最近的 UTF-8 字符边界作为光标位置。
        const int origin_x = x + 6;
        if (click_x <= origin_x) return 0;
        int best_index = 0;
        int best_dist = click_x - origin_x;
        int index = 0;
        while (index < len) {
            const unsigned char lead = static_cast<unsigned char>(text[index]);
            int seq = 1;
            if ((lead & 0xE0) == 0xC0) seq = 2;
            else if ((lead & 0xF0) == 0xE0) seq = 3;
            else if ((lead & 0xF8) == 0xF0) seq = 4;
            index = std::min(len, index + seq);
            char prefix[64] = {};
            std::memcpy(prefix, text, static_cast<size_t>(index));
            prefix[index] = 0;
            const int dist = std::abs(click_x - (origin_x + textWidth(prefix, 12)));
            if (dist <= best_dist) {
                best_index = index;
                best_dist = dist;
            }
        }
        return best_index;
    };

    if (inside && press_) {
        if (text_id_ == id) {
            text_edit_cursor_ = cursorForX(text_edit_, text_edit_len_, mouse_.x);
        } else {
            text_id_ = id;
            const std::string src = out_text ? *out_text : std::string();
            int len = std::min(static_cast<int>(src.size()), static_cast<int>(sizeof(text_edit_)) - 1);
            for (int i = 0; i < len; ++i) text_edit_[i] = src[static_cast<size_t>(i)];
            text_edit_[len] = 0;
            text_edit_len_ = len;
            text_edit_cursor_ = cursorForX(text_edit_, text_edit_len_, mouse_.x);
        }
    } else if (press_ && text_id_ == id && !inside) {
        commit();
    }

    if (text_id_ == id) {
        if (text_edit_cursor_ > text_edit_len_) text_edit_cursor_ = text_edit_len_;
        if (text_edit_cursor_ < 0) text_edit_cursor_ = 0;

        for (int i = 0; i < typed_count_;) {
            const unsigned char lead = static_cast<unsigned char>(typed_[i]);
            int seq = 1;
            if ((lead & 0xE0) == 0xC0) seq = 2;
            else if ((lead & 0xF0) == 0xE0) seq = 3;
            else if ((lead & 0xF8) == 0xF0) seq = 4;
            if (i + seq > typed_count_) break;
            if (text_edit_len_ + seq < static_cast<int>(sizeof(text_edit_))) {
                std::memmove(&text_edit_[text_edit_cursor_ + seq], &text_edit_[text_edit_cursor_],
                             static_cast<size_t>(text_edit_len_ - text_edit_cursor_) + 1);
                for (int k = 0; k < seq; ++k) text_edit_[text_edit_cursor_ + k] = typed_[i + k];
                text_edit_len_ += seq;
                text_edit_cursor_ += seq;
            }
            i += seq;
        }

        auto prevBoundary = [&](int index) {
            if (index <= 0) return 0;
            --index;
            while (index > 0 && (static_cast<unsigned char>(text_edit_[index]) & 0xC0) == 0x80) --index;
            return index;
        };
        auto nextBoundary = [&](int index) {
            if (index >= text_edit_len_) return text_edit_len_;
            ++index;
            while (index < text_edit_len_ && (static_cast<unsigned char>(text_edit_[index]) & 0xC0) == 0x80) ++index;
            return index;
        };

        if (key_left_) text_edit_cursor_ = prevBoundary(text_edit_cursor_);
        if (key_right_) text_edit_cursor_ = nextBoundary(text_edit_cursor_);
        if (key_home_) text_edit_cursor_ = 0;
        if (key_end_) text_edit_cursor_ = text_edit_len_;
        if (key_backspace_ && text_edit_cursor_ > 0) {
            const int prev = prevBoundary(text_edit_cursor_);
            const int count = text_edit_cursor_ - prev;
            std::memmove(&text_edit_[prev], &text_edit_[text_edit_cursor_],
                         static_cast<size_t>(text_edit_len_ - text_edit_cursor_) + 1);
            text_edit_len_ -= count;
            text_edit_cursor_ = prev;
        }
        if (key_delete_ && text_edit_cursor_ < text_edit_len_) {
            const int next = nextBoundary(text_edit_cursor_);
            const int count = next - text_edit_cursor_;
            std::memmove(&text_edit_[text_edit_cursor_], &text_edit_[next],
                         static_cast<size_t>(text_edit_len_ - next) + 1);
            text_edit_len_ -= count;
        }
        if (key_return_) commit();
        if (key_escape_) text_id_ = 0;
    }

    const bool focused = (text_id_ == id);
    fill(x, y, w, h, focused ? style().input_bg_focus : style().input_bg);
    stroke(x, y, w, h, focused ? style().accent : style().button_border);
    const int ty = y + (h - 17) / 2;
    if (focused) {
        text(x + 6, ty, text_edit_, style().text, 12);
        char prefix[64];
        const int cursor = std::clamp(text_edit_cursor_, 0, text_edit_len_);
        std::memcpy(prefix, text_edit_, static_cast<size_t>(cursor));
        prefix[cursor] = 0;
        const int caret_x = x + 6 + textWidth(prefix, 12);
        fill(caret_x, y + 3, 1, h - 6, style().caret);
        setImeAnchor(caret_x, y + 3, h - 6);
    } else {
        text(x + 6, ty, out_text ? out_text->c_str() : "", style().text, 12);
    }
    if (inside) setCursorHand(true);
    return changed;
}

}  // namespace core
}  // namespace cec

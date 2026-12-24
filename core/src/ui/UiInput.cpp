#include "ui/Ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace cec {
namespace core {

namespace detail_uiinput {

// 数值显示格式化：接近整数的值按整数输出，避免浮点误差把 90 显示成 89.99 或 90.000001。
inline void formatNumberValue(float value, char* out, size_t out_size) {
    if (!out || out_size == 0) return;
    const double d = static_cast<double>(value);
    const double nearest = std::round(d);
    if (std::fabs(d - nearest) < 5e-4) {
        const long long integer = static_cast<long long>(nearest);
        std::snprintf(out, out_size, "%lld", integer == 0 ? 0 : integer);
        return;
    }
    const double rounded = std::round(d * 100.0) / 100.0;
    std::snprintf(out, out_size, "%.2f", rounded);
}

}  // namespace detail_uiinput
using namespace detail_uiinput;

int Ui::caretIndexForX(const char* text, int len, int origin_x, int click_x, int font_size) {
    if (!text || len <= 0) return 0;
    int best_index = 0;
    int best_dist = std::abs(click_x - origin_x);
    int index = 0;
    while (index < len) {
        const unsigned char lead = static_cast<unsigned char>(text[index]);
        int seq = 1;
        if ((lead & 0xE0) == 0xC0) seq = 2;
        else if ((lead & 0xF0) == 0xE0) seq = 3;
        else if ((lead & 0xF8) == 0xF0) seq = 4;
        index = std::min(len, index + seq);
        std::string prefix(text, static_cast<size_t>(index));
        const int dist = std::abs(click_x - (origin_x + textWidth(prefix.c_str(), font_size)));
        if (dist <= best_dist) {
            best_index = index;
            best_dist = dist;
        }
    }
    return best_index;
}

bool Ui::numberField(int id, int x, int y, int w, float* value, float lo, float hi, const char* suffix,
                     Rgba border) {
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
        edit_selection_anchor_ = -1;
        edit_dragging_ = false;
    };
    auto selectionStart = [&]() {
        return edit_selection_anchor_ >= 0 ? std::min(edit_selection_anchor_, edit_cursor_) : edit_cursor_;
    };
    auto selectionEnd = [&]() {
        return edit_selection_anchor_ >= 0 ? std::max(edit_selection_anchor_, edit_cursor_) : edit_cursor_;
    };
    auto hasSelection = [&]() { return edit_selection_anchor_ >= 0 && edit_selection_anchor_ != edit_cursor_; };
    auto eraseSelection = [&]() {
        if (!hasSelection()) return false;
        const int start = std::clamp(selectionStart(), 0, edit_len_);
        const int end = std::clamp(selectionEnd(), 0, edit_len_);
        if (end <= start) return false;
        std::memmove(&edit_text_[start], &edit_text_[end], static_cast<size_t>(edit_len_ - end) + 1);
        edit_len_ -= end - start;
        edit_cursor_ = start;
        edit_selection_anchor_ = start;
        edit_dragging_ = false;
        return true;
    };
    // 数值框文字右对齐（含后缀），按点击位置计算可编辑文本中的字符边界索引。
    auto cursorForNumber = [&](const char* editable, int editable_len) {
        char full[64];
        std::snprintf(full, sizeof(full), "%s%s", editable, suffix ? suffix : "");
        const int text_x = x + w - textWidth(full, 12) - 6;
        return caretIndexForX(editable, editable_len, text_x, mouse_.x, 12);
    };

    if (inside && press_) {
        if (edit_id_ == id) {
            edit_cursor_ = cursorForNumber(edit_text_, edit_len_);
            edit_selection_anchor_ = edit_cursor_;
            edit_dragging_ = true;
            // 已聚焦时再次点击只移动光标，不重新进入覆盖输入状态。
            edit_fresh_ = false;
        } else if (edit_id_ == 0) {
            edit_id_ = id;
            formatNumberValue(*value, edit_text_, sizeof(edit_text_));
            edit_len_ = static_cast<int>(std::strlen(edit_text_));
            edit_cursor_ = cursorForNumber(edit_text_, edit_len_);
            edit_selection_anchor_ = edit_cursor_;
            edit_dragging_ = true;
            edit_fresh_ = (edit_cursor_ == edit_len_);
        } else {
            pending_focus_id_ = id;
            formatNumberValue(*value, pending_text_, sizeof(pending_text_));
            pending_len_ = static_cast<int>(std::strlen(pending_text_));
            pending_cursor_ = cursorForNumber(pending_text_, pending_len_);
            pending_anchor_ = pending_cursor_;
            pending_dragging_ = true;
            pending_fresh_ = (pending_cursor_ == pending_len_);
        }
    } else if (press_ && edit_id_ == id && !inside) {
        commit();
    }

    if (edit_id_ == id) {
        if (edit_cursor_ > edit_len_) edit_cursor_ = edit_len_;
        if (edit_cursor_ < 0) edit_cursor_ = 0;
        if (edit_selection_anchor_ > edit_len_) edit_selection_anchor_ = edit_len_;
        if (edit_selection_anchor_ < -1) edit_selection_anchor_ = -1;
        if (edit_selection_anchor_ < 0) edit_selection_anchor_ = edit_cursor_;

        // 鼠标按住拖动扩大选区；松开后保留选区供复制或替换。
        if (edit_dragging_ && mouse_down_) {
            const int next_cursor = cursorForNumber(edit_text_, edit_len_);
            if (next_cursor != edit_cursor_) {
                edit_cursor_ = next_cursor;
                edit_fresh_ = false;
            }
        } else if (!mouse_down_) {
            edit_dragging_ = false;
        }
        if (inside && mouse_.double_click) {
            edit_selection_anchor_ = 0;
            edit_cursor_ = edit_len_;
            edit_dragging_ = false;
            edit_fresh_ = false;
        }
        if (key_select_all_) {
            edit_selection_anchor_ = 0;
            edit_cursor_ = edit_len_;
            edit_dragging_ = false;
            edit_fresh_ = false;
        }

        for (int i = 0; i < typed_count_; ++i) {
            char c = typed_[i];
            bool ok = (c >= '0' && c <= '9') || c == '.' || c == '-';
            if (!ok) continue;
            if (edit_fresh_) {
                edit_text_[0] = 0;
                edit_len_ = 0;
                edit_cursor_ = 0;
                edit_selection_anchor_ = 0;
                edit_fresh_ = false;
            }
            if (hasSelection()) eraseSelection();
            if (c == '-' && edit_cursor_ != 0) continue;
            if (c == '.' && std::strchr(edit_text_, '.') != nullptr) continue;
            if (edit_len_ < static_cast<int>(sizeof(edit_text_)) - 1) {
                std::memmove(&edit_text_[edit_cursor_ + 1], &edit_text_[edit_cursor_],
                             static_cast<size_t>(edit_len_ - edit_cursor_) + 1);
                edit_text_[edit_cursor_] = c;
                ++edit_len_;
                ++edit_cursor_;
                edit_selection_anchor_ = edit_cursor_;
            }
        }
        if (key_left_) {
            edit_cursor_ = hasSelection() ? selectionStart() : std::max(0, edit_cursor_ - 1);
            edit_selection_anchor_ = edit_cursor_;
            edit_dragging_ = false;
            edit_fresh_ = false;
        }
        if (key_right_) {
            edit_cursor_ = hasSelection() ? selectionEnd() : std::min(edit_len_, edit_cursor_ + 1);
            edit_selection_anchor_ = edit_cursor_;
            edit_dragging_ = false;
            edit_fresh_ = false;
        }
        if (key_home_) {
            edit_cursor_ = 0;
            edit_selection_anchor_ = 0;
            edit_dragging_ = false;
            edit_fresh_ = false;
        }
        if (key_end_) {
            edit_cursor_ = edit_len_;
            edit_selection_anchor_ = edit_cursor_;
            edit_dragging_ = false;
            edit_fresh_ = false;
        }
        if (key_backspace_) {
            if (!eraseSelection() && edit_cursor_ > 0) {
                std::memmove(&edit_text_[edit_cursor_ - 1], &edit_text_[edit_cursor_],
                             static_cast<size_t>(edit_len_ - edit_cursor_) + 1);
                --edit_cursor_;
                --edit_len_;
                edit_selection_anchor_ = edit_cursor_;
            }
            edit_fresh_ = false;
        }
        if (key_delete_) {
            if (!eraseSelection() && edit_cursor_ < edit_len_) {
                std::memmove(&edit_text_[edit_cursor_], &edit_text_[edit_cursor_ + 1],
                             static_cast<size_t>(edit_len_ - edit_cursor_));
                --edit_len_;
                edit_selection_anchor_ = edit_cursor_;
            }
            edit_fresh_ = false;
        }
        if (key_copy_) {
            if (hasSelection()) {
                (void)setClipboardTextUtf8(std::string(edit_text_ + selectionStart(),
                                                       static_cast<size_t>(selectionEnd() - selectionStart())));
            } else {
                (void)setClipboardTextUtf8(std::string(edit_text_, static_cast<size_t>(edit_len_)));
            }
        }
        if (key_paste_) {
            std::string clipboard;
            if (getClipboardTextUtf8(&clipboard) && !clipboard.empty()) {
                if (hasSelection()) eraseSelection();
                if (edit_fresh_) {
                    edit_text_[0] = 0;
                    edit_len_ = 0;
                    edit_cursor_ = 0;
                    edit_selection_anchor_ = 0;
                    edit_fresh_ = false;
                }
                for (char c : clipboard) {
                    const bool ok = (c >= '0' && c <= '9') || c == '.' || c == '-';
                    if (!ok) continue;
                    if (c == '-' && edit_cursor_ != 0) continue;
                    if (c == '.' && std::strchr(edit_text_, '.') != nullptr) continue;
                    if (edit_len_ < static_cast<int>(sizeof(edit_text_)) - 1) {
                        std::memmove(&edit_text_[edit_cursor_ + 1], &edit_text_[edit_cursor_],
                                     static_cast<size_t>(edit_len_ - edit_cursor_) + 1);
                        edit_text_[edit_cursor_++] = c;
                        ++edit_len_;
                        edit_selection_anchor_ = edit_cursor_;
                    }
                }
            }
        }
        if (key_return_) commit();
        if (key_escape_) {
            edit_id_ = 0;
            edit_selection_anchor_ = -1;
            edit_dragging_ = false;
        }
    }

    const bool focused = (edit_id_ == id);
    fill(x, y, w, 18, focused ? style().input_bg_focus : style().input_bg);
    const Rgba border_color = border.a != 0 ? border : (focused ? style().accent : style().button_border);
    stroke(x, y, w, 18, border_color);

    char buffer[48];
    if (!focused) {
        char number[24];
        formatNumberValue(*value, number, sizeof(number));
        std::snprintf(buffer, sizeof(buffer), "%s%s", number, suffix ? suffix : "");
    } else {
        std::snprintf(buffer, sizeof(buffer), "%s%s", edit_text_, suffix ? suffix : "");
    }
    int text_w = textWidth(buffer, 12);
    const int text_x = x + w - text_w - 6;
    if (focused && hasSelection()) {
        const int start = std::clamp(selectionStart(), 0, edit_len_);
        const int end = std::clamp(selectionEnd(), 0, edit_len_);
        if (end > start) {
            char prefix[sizeof(edit_text_)];
            std::memcpy(prefix, edit_text_, static_cast<size_t>(start));
            prefix[start] = 0;
            const int sel_x1 = text_x + textWidth(prefix, 12);
            std::memcpy(prefix, edit_text_, static_cast<size_t>(end));
            prefix[end] = 0;
            const int sel_x2 = text_x + textWidth(prefix, 12);
            Rgba selection_color = style().accent;
            selection_color.a = 140;
            fill(sel_x1, y + 2, std::max(1, sel_x2 - sel_x1), 14, selection_color);
        }
    }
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
    auto syncOutText = [&]() {
        if (!out_text) return;
        std::string next(text_edit_, static_cast<size_t>(text_edit_len_));
        if (next != *out_text) {
            *out_text = next;
            changed = true;
        }
    };
    auto commit = [&]() {
        syncOutText();
        text_id_ = 0;
        text_edit_selection_anchor_ = -1;
        text_dragging_ = false;
    };
    auto cursorForX = [&](const char* text, int len, int click_x) {
        return caretIndexForX(text, len, x + 6, click_x, 12);
    };
    auto hasSelection = [&]() {
        return text_edit_selection_anchor_ >= 0 && text_edit_selection_anchor_ != text_edit_cursor_;
    };
    auto selectionStart = [&]() {
        return std::min(text_edit_selection_anchor_, text_edit_cursor_);
    };
    auto selectionEnd = [&]() {
        return std::max(text_edit_selection_anchor_, text_edit_cursor_);
    };
    auto eraseSelection = [&]() {
        if (!hasSelection()) return false;
        const int start = selectionStart();
        const int end = selectionEnd();
        std::memmove(&text_edit_[start], &text_edit_[end],
                     static_cast<size_t>(text_edit_len_ - end) + 1);
        text_edit_len_ -= end - start;
        text_edit_cursor_ = start;
        text_edit_selection_anchor_ = start;
        text_dragging_ = false;
        return true;
    };

    if (inside && press_) {
        if (text_id_ == id) {
            text_edit_cursor_ = cursorForX(text_edit_, text_edit_len_, mouse_.x);
            text_edit_selection_anchor_ = text_edit_cursor_;
            text_dragging_ = true;
        } else {
            text_id_ = id;
            const std::string src = out_text ? *out_text : std::string();
            int len = std::min(static_cast<int>(src.size()), static_cast<int>(sizeof(text_edit_)) - 1);
            for (int i = 0; i < len; ++i) text_edit_[i] = src[static_cast<size_t>(i)];
            text_edit_[len] = 0;
            text_edit_len_ = len;
            text_edit_cursor_ = cursorForX(text_edit_, text_edit_len_, mouse_.x);
            text_edit_selection_anchor_ = text_edit_cursor_;
            text_dragging_ = true;
        }
    } else if (press_ && text_id_ == id && !inside) {
        commit();
    }

    if (text_id_ == id) {
        if (text_edit_cursor_ > text_edit_len_) text_edit_cursor_ = text_edit_len_;
        if (text_edit_cursor_ < 0) text_edit_cursor_ = 0;
        if (text_edit_selection_anchor_ > text_edit_len_) text_edit_selection_anchor_ = text_edit_len_;
        if (text_edit_selection_anchor_ < -1) text_edit_selection_anchor_ = -1;
        if (text_edit_selection_anchor_ < 0) text_edit_selection_anchor_ = text_edit_cursor_;

        // 鼠标按住拖动扩大选区；松开后保留选区供 Ctrl+C 复制。
        if (text_dragging_ && mouse_down_) {
            text_edit_cursor_ = cursorForX(text_edit_, text_edit_len_, mouse_.x);
        } else if (!mouse_down_) {
            text_dragging_ = false;
        }
        if (inside && mouse_.double_click) {
            text_edit_selection_anchor_ = 0;
            text_edit_cursor_ = text_edit_len_;
            text_dragging_ = false;
        }
        if (key_select_all_) {
            text_edit_selection_anchor_ = 0;
            text_edit_cursor_ = text_edit_len_;
            text_dragging_ = false;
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

        if (typed_count_ > 0) {
            if (hasSelection()) eraseSelection();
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
            text_edit_selection_anchor_ = text_edit_cursor_;
        }

        const bool selected = hasSelection();
        if (key_left_) {
            text_edit_cursor_ = selected ? selectionStart() : prevBoundary(text_edit_cursor_);
            text_edit_selection_anchor_ = text_edit_cursor_;
            text_dragging_ = false;
        }
        if (key_right_) {
            text_edit_cursor_ = selected ? selectionEnd() : nextBoundary(text_edit_cursor_);
            text_edit_selection_anchor_ = text_edit_cursor_;
            text_dragging_ = false;
        }
        if (key_home_) {
            text_edit_cursor_ = 0;
            text_edit_selection_anchor_ = 0;
            text_dragging_ = false;
        }
        if (key_end_) {
            text_edit_cursor_ = text_edit_len_;
            text_edit_selection_anchor_ = text_edit_cursor_;
            text_dragging_ = false;
        }
        if (key_backspace_) {
            if (!eraseSelection() && text_edit_cursor_ > 0) {
                const int prev = prevBoundary(text_edit_cursor_);
                const int count = text_edit_cursor_ - prev;
                std::memmove(&text_edit_[prev], &text_edit_[text_edit_cursor_],
                             static_cast<size_t>(text_edit_len_ - text_edit_cursor_) + 1);
                text_edit_len_ -= count;
                text_edit_cursor_ = prev;
            }
            text_edit_selection_anchor_ = text_edit_cursor_;
            text_dragging_ = false;
        }
        if (key_delete_) {
            if (!eraseSelection() && text_edit_cursor_ < text_edit_len_) {
                const int next = nextBoundary(text_edit_cursor_);
                const int count = next - text_edit_cursor_;
                std::memmove(&text_edit_[text_edit_cursor_], &text_edit_[next],
                             static_cast<size_t>(text_edit_len_ - next) + 1);
                text_edit_len_ -= count;
            }
            text_edit_selection_anchor_ = text_edit_cursor_;
            text_dragging_ = false;
        }
        if (key_paste_) {
            if (hasSelection()) eraseSelection();
            std::string clipboard;
            if (getClipboardTextUtf8(&clipboard) && !clipboard.empty()) {
                std::string filtered;
                filtered.reserve(clipboard.size());
                for (char c : clipboard) {
                    if (c == '\r' || c == '\n' || c == '\t') continue;
                    if (static_cast<unsigned char>(c) < 0x20) continue;
                    filtered.push_back(c);
                }
                const int room = static_cast<int>(sizeof(text_edit_)) - 1 - text_edit_len_;
                int insert_len = std::min(static_cast<int>(filtered.size()), std::max(0, room));
                while (insert_len > 0 && insert_len < static_cast<int>(filtered.size()) &&
                       (static_cast<unsigned char>(filtered[static_cast<size_t>(insert_len)]) & 0xC0) == 0x80) {
                    --insert_len;
                }
                if (insert_len > 0) {
                    std::memmove(&text_edit_[text_edit_cursor_ + insert_len], &text_edit_[text_edit_cursor_],
                                 static_cast<size_t>(text_edit_len_ - text_edit_cursor_) + 1);
                    for (int k = 0; k < insert_len; ++k) {
                        text_edit_[text_edit_cursor_ + k] = filtered[static_cast<size_t>(k)];
                    }
                    text_edit_len_ += insert_len;
                    text_edit_cursor_ += insert_len;
                }
            }
            text_edit_selection_anchor_ = text_edit_cursor_;
        }
        if (key_copy_) {
            if (hasSelection()) {
                const int start = selectionStart();
                const int end = selectionEnd();
                (void)setClipboardTextUtf8(std::string(text_edit_ + start, static_cast<size_t>(end - start)));
            } else {
                (void)setClipboardTextUtf8(std::string(text_edit_, static_cast<size_t>(text_edit_len_)));
            }
        }
        if (key_return_) {
            commit();
        } else if (key_escape_) {
            text_id_ = 0;
            text_edit_selection_anchor_ = -1;
            text_dragging_ = false;
        } else {
            // 实时同步到外部字符串：输入框内容一变化即可查询/生效，无需按回车或失焦。
            syncOutText();
        }
    }

    const bool focused = (text_id_ == id);
    fill(x, y, w, h, focused ? style().input_bg_focus : style().input_bg);
    stroke(x, y, w, h, focused ? style().accent : style().button_border);
    const int ty = y + (h - 17) / 2;
    if (focused) {
        if (hasSelection()) {
            const int start = std::clamp(selectionStart(), 0, text_edit_len_);
            const int end = std::clamp(selectionEnd(), 0, text_edit_len_);
            if (end > start) {
                char prefix[sizeof(text_edit_)];
                std::memcpy(prefix, text_edit_, static_cast<size_t>(start));
                prefix[start] = 0;
                const int sel_x1 = x + 6 + textWidth(prefix, 12);
                std::memcpy(prefix, text_edit_, static_cast<size_t>(end));
                prefix[end] = 0;
                const int sel_x2 = x + 6 + textWidth(prefix, 12);
                Rgba selection_color = style().accent;
                selection_color.a = 140;
                fill(sel_x1, y + 2, std::max(1, sel_x2 - sel_x1), h - 4, selection_color);
            }
        }
        text(x + 6, ty, text_edit_, style().text, 12);
        char prefix[sizeof(text_edit_)];
        const int cursor = std::clamp(text_edit_cursor_, 0, text_edit_len_);
        std::memcpy(prefix, text_edit_, static_cast<size_t>(cursor));
        prefix[cursor] = 0;
        const int caret_x = x + 6 + textWidth(prefix, 12);
        fill(caret_x, y + 3, 1, h - 6, style().caret);
        int ime_caret_x = caret_x;
        if (input_state_ && input_state_->ime_composition_len > 0) {
            const int comp_max = std::min(input_state_->ime_composition_len,
                                          static_cast<int>(sizeof(input_state_->ime_composition)) - 1);
            char comp[sizeof(input_state_->ime_composition)];
            std::memcpy(comp, input_state_->ime_composition, static_cast<size_t>(comp_max));
            comp[comp_max] = 0;
            const int comp_w = textWidth(comp, 12);
            text(caret_x, ty, comp, style().accent, 12, false, std::max(10, w - (caret_x - x) - 6));
            fill(caret_x, y + h - 4, std::max(1, comp_w), 1, style().accent);
            ime_caret_x = caret_x + comp_w;
        }
        setImeAnchor(ime_caret_x, y + 3, h - 6);
    } else {
        text(x + 6, ty, out_text ? out_text->c_str() : "", style().text, 12);
    }
    if (inside) setCursorHand(true);
    return changed;
}
}  // namespace core
}  // namespace cec

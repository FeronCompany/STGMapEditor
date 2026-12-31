#include "workbench/ClassEditorViews.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "editor/EditorPorts.h"
#include "editor/EditorViewContext.h"
#include "editor/EditorUiIds.h"
#include "editor/EditorDocument.h"
#include "editor/EditorPreferences.h"
#include "editor/EditorStatus.h"
#include "editor/EditorHistory.h"
#include "editor/MaterialService.h"
#include "editor/MeshService.h"
#include "editor/AudioService.h"
#include "editor/ViewportGrid.h"
#include "editor/TransformGizmo.h"
#include "audio/AudioAsset.h"
#include "i18n/I18n.h"
#include "math/AxisMode.h"
#include "panels/EditorSectionShared.h"
#include "physics/ColliderShape.h"
#include "render/MeshAsset.h"
#include "scene/CameraComponent.h"
#include "scene/ColliderComponent.h"
#include "scene/Component.h"
#include "scene/MaterialSlot.h"
#include "scene/SkeletalMeshComponent.h"
#include "scene/SoundSourceComponent.h"
#include "scene/StaticMeshComponent.h"
#include "ui/Theme.h"
#include "ui/UiScrollView.h"
#include "ui/ViewportWidgets.h"
#include "workbench/ClassEditorHelpers.h"
#include "workbench/ClassEditorWorkbench.h"

namespace cec {
namespace editor {

using namespace detail_classeditor;

using RowHit = ClassEditorSession::RowHit;

void ClassEditorHeaderView::drawSelf(core::Ui& ui) {
    const int rx = x();
    const int ry = y();
    const int rw = width();
    const int rh = height();
    ui.fill(rx, ry, rw, rh, theme::palette().bar_bg);
    ui.fill(rx, ry + rh - 1, rw, 1, theme::palette().panel_border);
    ui.blockRect(rx, ry, rw, rh);
    const std::string title = std::string(tr(Str::WorkbenchClassEditor)) + " · " + session_.class_name_;
    ui.text(rx + 16, ry + 3, title.c_str(), theme::palette().text, 15, true);
    if (workbench_.classReadOnly()) {
        const char* tag = tr(Str::ClassEditorReadOnlyTag);
        const int title_w = ui.textWidth(title.c_str(), 15, true);
        const int tag_w = ui.textWidth(tag, 11, true);
        const int tx = rx + 16 + title_w + 12;
        ui.fill(tx, ry + 4, tag_w + 14, 20, theme::palette().panel_bg_soft);
        ui.stroke(tx, ry + 4, tag_w + 14, 20, theme::palette().warning);
        ui.text(tx + 7, ry + 7, tag, theme::palette().warning, 11, true);
    }
    std::string subtitle = std::string(tr(Str::ClassEditorClassType)) + ": " + session_.class_type_key_ + " · " +
                           workbench_.classSourceLabel();
    if (workbench_.classReadOnly()) subtitle += std::string(" · ") + tr(Str::ClassEditorReadOnlyTag);
    ui.text(rx + 17, ry + 24, subtitle.c_str(), theme::palette().text_faint, 11);

    const std::string back_label =
        std::string(tr(Str::WorkbenchClassEditorBack)) + "  [" +
        ctx_.preferences.shortcuts_.get(ShortcutAction::BackToMainWorkbench).toString() + "]";
    const int bw = std::max(150, ui.textWidth(back_label.c_str(), 13) + 28);
    if (ui.button(kIdBack, rx + rw - bw - 12, ry + (rh - 28) / 2, bw, 28, back_label.c_str(), false)) {
        workbench_.persistClassData();
        ctx_.workbenches.returnToMainWorkbench();
    }
}

void ClassEditorGraphView::drawSelf(core::Ui& ui) {
    const WorkbenchRect r{x(), y(), width(), height()};
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = std::max(80, r.w - 24);
    ui.header(cx, r.y + 10, cw, tr(Str::ClassEditorComponents));
    ui.fill(cx, r.y + 28, cw, 1, theme::palette().panel_border);
    const int bottom = r.y + r.h - 8;
    int cy = r.y + 36;

    // 只读 C++ 类用只读提示替代搜索框；可写类显示组件搜索框。
    const bool read_only = workbench_.classReadOnly();
    if (read_only) {
        if (cy + 24 <= bottom) {
            ui.fill(cx, cy, cw, 24, theme::palette().panel_bg_soft);
            ui.stroke(cx, cy, cw, 24, theme::palette().panel_border);
            ui.text(cx + 6, cy + 5, tr(Str::ClassEditorReadOnlyShort), theme::palette().text_dim, 11, false,
                    cw - 12);
        }
        cy += 30;
    } else {
        if (cy + 24 <= bottom) {
            ui.textField(kIdComponentSearch, cx, cy, cw, 24, &session_.component_search_);
            if (session_.component_search_.empty() && !ctx_.ui.isEditingText()) {
                ui.text(cx + 6, cy + 5, tr(Str::ClassEditorSearchHint), theme::palette().text_faint, 11);
            }
        }
        cy += 30;
    }
    if (!session_.template_actor_) return;
    session_.row_hits_.clear();

    // 搜索结果列表：点击后添加为当前选中组件的子组件；选中只读组件或无选中时自动成为根组件。
    const std::string query = read_only ? std::string() : trimName(session_.component_search_);
    if (!query.empty()) {
        std::vector<int> matches;
        for (int i = 0; i < kSearchCatalogCount; ++i) {
            if (searchEntryMatches(kSearchCatalog[i], query)) matches.push_back(i);
        }
        if (matches.empty()) {
            if (cy + 20 <= bottom) {
                ui.text(cx, cy + 2, tr(Str::ClassEditorNoSearchResult), theme::palette().text_dim, 12);
            }
            cy += 24;
        } else {
            const int max_results = 5;
            for (size_t i = 0; i < matches.size() && static_cast<int>(i) < max_results; ++i) {
                if (cy + 24 > bottom) break;
                const SearchCatalogEntry& entry = kSearchCatalog[matches[i]];
                if (ui.listRow(kIdSearchResult + static_cast<int>(i), cx, cy, cw, 24, searchEntryLabel(entry),
                               false)) {
                    const int component_kind = entry.kind;
                    session_.component_search_.clear();
                    core::Component* parent = session_.selected_component_;
                    if (workbench_.isComponentLocked(parent)) parent = nullptr;
                    workbench_.addComponentOfKind(component_kind, parent);
                    return;
                }
                cy += 27;
            }
            cy += 4;
        }
        if (cy + 8 <= bottom) {
            ui.fill(cx, cy, cw, 1, theme::palette().panel_border);
            cy += 8;
        }
    }

    if (session_.template_actor_->components().empty()) {
        const int root_row_h = 24;
        if (cy + root_row_h <= bottom) {
            // 空类显示 root 节点占位：右键可快速添加组件，添加后由新组件覆盖 root。
            ui.listRow(kIdGraphRoot, cx, cy, cw, root_row_h, tr(Str::ClassEditorRootNode), false);
            ui.stroke(cx + 10, cy + 6, 12, 12, theme::palette().text_dim);
            const core::MouseState& mouse = ctx_.input.mouse;
            const bool root_hovered =
                mouse.x >= cx && mouse.y >= cy && mouse.x < cx + cw && mouse.y < cy + root_row_h;
            if (ui.isInputPhase() && mouse.right_pressed) {
                if (root_hovered && !workbench_.classReadOnly() && !ctx_.ui.popupOpen()) {
                    session_.selected_component_ = nullptr;
                    session_.context_component_ = nullptr;
                    session_.context_root_ = true;
                    session_.context_menu_open_ = true;
                    session_.context_submenu_open_ = false;
                    session_.context_menu_x_ = mouse.x;
                    session_.context_menu_y_ = mouse.y;
                } else {
                    session_.context_menu_open_ = false;
                    session_.context_submenu_open_ = false;
                    session_.context_root_ = false;
                    session_.context_component_ = nullptr;
                }
            }
            cy += root_row_h + 4;
        }
        if (cy + 20 <= bottom) {
            ui.text(cx, cy + 2, tr(Str::ClassEditorNoComponents), theme::palette().text_faint, 11, false, cw);
        }
        return;
    }

    std::vector<core::Component*> components;
    std::vector<int> depths;
    workbench_.collectComponentRows(&components, &depths);
    const int row_h = 24;
    for (size_t i = 0; i < components.size(); ++i) {
        core::Component* component = components[i];
        if (!component) continue;
        if (cy + row_h > bottom) break;
        const int depth = std::min(depths[i], 6);
        const int indent = depth * 14;
        const int rx = cx + indent;
        const int rw = std::max(40, cw - indent);
        if (component->parent() != nullptr && indent > 0) {
            ui.fill(rx - 8, cy + 1, 1, row_h - 2, theme::palette().panel_border);
            ui.fill(rx - 8, cy + row_h / 2, 6, 1, theme::palette().panel_border);
        }
        char label[160];
        componentLabel(component, label, sizeof(label));
        std::string row_label = label;
        const bool locked = workbench_.isComponentLocked(component);
        if (locked) {
            const bool inherited = !workbench_.classReadOnly() &&
                                   std::find(session_.inherited_components_.begin(), session_.inherited_components_.end(), component) !=
                                       session_.inherited_components_.end();
            row_label += "  [";
            row_label += inherited ? tr(Str::ClassEditorInheritedTag) : tr(Str::ClassEditorReadOnlyTag);
            row_label += "]";
        }
        const bool active = (component == session_.selected_component_);
        ui.listRow(kIdGraphRow + static_cast<int>(i), rx, cy, rw, row_h, row_label.c_str(), active);
        session_.row_hits_.push_back(RowHit{component, rx, cy, rw, row_h});
        const Rgba icon_color = active ? theme::palette().text_on_active : theme::palette().text_dim;
        if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(component)) {
            drawPrimitiveIcon(ui, static_cast<int>(mesh->mesh()), rx + 8, cy + 4, icon_color);
        } else if (dynamic_cast<core::ColliderComponent*>(component) != nullptr) {
            drawCollisionVolumeIcon(ui, rx + 8, cy + 4, icon_color);
        } else if (dynamic_cast<core::CameraComponent*>(component) != nullptr) {
            drawCameraIcon(ui, rx + 8, cy + 4, icon_color);
        } else {
            ui.fill(rx + 10, cy + 6, 12, 12, icon_color);
        }
        cy += row_h + 3;
    }

    if (session_.context_menu_open_ || !session_.drag_active_ || !session_.drag_source_) return;
    const core::MouseState& mouse = ctx_.input.mouse;
    core::Component* hovered = nullptr;
    RowHit hovered_hit;
    for (const RowHit& hit : session_.row_hits_) {
        if (mouse.x >= hit.x && mouse.y >= hit.y && mouse.x < hit.x + hit.w && mouse.y < hit.y + hit.h) {
            hovered = hit.component;
            hovered_hit = hit;
            break;
        }
    }
    if (hovered) {
        const bool valid_target = hovered != session_.drag_source_ && !workbench_.isComponentLocked(hovered) &&
                                  !workbench_.isSameOrDescendant(session_.drag_source_, hovered);
        ui.stroke(hovered_hit.x - 1, hovered_hit.y - 1, hovered_hit.w + 2, hovered_hit.h + 2,
                  valid_target ? theme::palette().accent : theme::palette().warning);
    }
    char drag_label[160];
    componentLabel(session_.drag_source_, drag_label, sizeof(drag_label));
    const int label_w = ui.textWidth(drag_label, 12);
    const int gx = mouse.x + 12;
    const int gy = mouse.y + 10;
    ui.fill(gx - 6, gy - 3, label_w + 16, 22, theme::palette().canvas_badge_bg);
    ui.stroke(gx - 6, gy - 3, label_w + 16, 22, theme::palette().accent);
    ui.text(gx + 2, gy, drag_label, theme::palette().canvas_badge_text, 12);
}

void ClassEditorGraphView::inputSelf(core::Ui& ui) {
    drawSelf(ui);
    handleGraphInput(ui);
}

void ClassEditorGraphView::handleGraphInput(core::Ui& ui) {
    if (!session_.template_actor_ || session_.template_actor_->components().empty()) return;
    const core::MouseState& mouse = ctx_.input.mouse;
    core::Component* hovered = nullptr;
    for (const RowHit& hit : session_.row_hits_) {
        if (mouse.x >= hit.x && mouse.y >= hit.y && mouse.x < hit.x + hit.w && mouse.y < hit.y + hit.h) {
            hovered = hit.component;
            break;
        }
    }
    if (mouse.right_pressed) {
        if (hovered && !ctx_.ui.popupOpen()) {
            if (session_.selected_component_ != hovered) {
                session_.selected_component_ = hovered;
                workbench_.syncComponentEditor();
            }
            if (!workbench_.classReadOnly()) {
                session_.context_component_ = hovered;
                session_.context_root_ = false;
                session_.context_menu_open_ = true;
                session_.context_submenu_open_ = false;
                session_.context_menu_x_ = mouse.x;
                session_.context_menu_y_ = mouse.y;
            } else {
                session_.context_menu_open_ = false;
                session_.context_submenu_open_ = false;
                session_.context_root_ = false;
                session_.context_component_ = nullptr;
            }
        } else if (!hovered) {
            session_.context_menu_open_ = false;
            session_.context_submenu_open_ = false;
            session_.context_root_ = false;
            session_.context_component_ = nullptr;
        }
    }
    if (session_.context_menu_open_) return;
    if (mouse.left_pressed) {
        session_.drag_source_ = hovered;
        session_.drag_start_x_ = mouse.x;
        session_.drag_start_y_ = mouse.y;
        session_.drag_active_ = false;
    }
    if (mouse.left && session_.drag_source_ && !workbench_.isComponentLocked(session_.drag_source_)) {
        if (std::abs(mouse.x - session_.drag_start_x_) > 5 || std::abs(mouse.y - session_.drag_start_y_) > 5) {
            session_.drag_active_ = true;
        }
    }
    if (mouse.left_released && session_.drag_source_) {
        core::Component* source = session_.drag_source_;
        if (session_.drag_active_) {
            if (hovered && hovered != source && session_.template_actor_ && !workbench_.isComponentLocked(source) &&
                !workbench_.isComponentLocked(hovered)) {
                if (!workbench_.isSameOrDescendant(source, hovered)) {
                    workbench_.pushUndo(Str::UndoClassReParent);
                    const bool invert = source->parent() == hovered;
                    workbench_.reparentComponentPreservingWorld(source, hovered, invert);
                }
            }
        } else if (hovered == source) {
            workbench_.selectComponent(source);
        }
        session_.drag_source_ = nullptr;
        session_.drag_active_ = false;
    }
}



void ClassEditorBasicParamsView::drawSelf(core::Ui& ui) {
    const WorkbenchRect r{x(), y(), width(), height()};
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    const bool read_only = workbench_.classReadOnly();
    const bool defaults_editable = workbench_.classDefaultsEditable();
    ui.header(cx, r.y + 10, cw, tr(Str::ClassEditorBasicParams));
    if (read_only) {
        const char* tag = tr(Str::ClassEditorReadOnlyTag);
        const int tag_w = ui.textWidth(tag, 11, true);
        ui.text(r.x + r.w - 12 - tag_w - 4, r.y + 11, tag, theme::palette().warning, 11, true);
    }
    ui.fill(cx, r.y + 28, cw, 1, theme::palette().panel_border);
    const int top = r.y + 36;
    const int bottom = r.y + r.h - 8;
    if (bottom - top < 8 || !session_.template_actor_) {
        if (scroll_view_) scroll_view_->visible = false;
        return;
    }

    const int view_h = bottom - top;
    if (scroll_view_) {
        scroll_view_->visible = true;
        scroll_view_->setBounds(r.x, top, r.w, view_h);
        scroll_view_->setContentHeight(static_cast<float>(std::max(session_.basic_content_height_, view_h)));
    }
}



void ClassEditorComponentParamsView::drawSelf(core::Ui& ui) {
    const WorkbenchRect r{x(), y(), width(), height()};
    if (!session_.selected_component_ || !session_.template_actor_ || r.w <= 0 || r.h <= 0) {
        if (scroll_view_) scroll_view_->visible = false;
        return;
    }
    ui.panel(r.x, r.y, r.w, r.h);
    const int cx = r.x + 12;
    const int cw = r.w - 24;
    char header_label[160];
    componentLabel(session_.selected_component_, header_label, sizeof(header_label));
    ui.header(cx, r.y + 10, cw, header_label);
    ui.fill(cx, r.y + 28, cw, 1, theme::palette().panel_border);
    if (!ctx_.ui.popupOpen() &&
        (session_.mesh_items_revision_ != ctx_.meshes.revision() || session_.mesh_items_root_ != ctx_.meshes.meshResourceDir())) {
        workbench_.refreshMeshItems();
    }
    if (workbench_.isComponentLocked(session_.selected_component_)) {
        if (scroll_view_) scroll_view_->visible = false;
        drawLockedParams(ui);
        return;
    }
    const int top = r.y + 36;
    const int bottom = r.y + r.h - 8;
    if (bottom - top < 8) {
        if (scroll_view_) scroll_view_->visible = false;
        return;
    }

    const int view_h = bottom - top;
    if (scroll_view_) {
        scroll_view_->visible = true;
        scroll_view_->setBounds(r.x, top, r.w, view_h);
        scroll_view_->setContentHeight(static_cast<float>(std::max(session_.component_content_height_, view_h)));
    }
}



void ClassEditorViewportFrameView::drawSelf(core::Ui& ui) {
    const WorkbenchRect r{x(), y(), width(), height()};
    if (r.w <= 0 || r.h <= 0) return;
    ui.stroke(r.x, r.y, r.w, r.h, theme::palette().panel_border);
    ui.blockRect(r.x, r.y, r.w, r.h);

    const char* title = tr(Str::ClassEditorViewport);
    const int title_w = ui.textWidth(title, 12);
    ui.fill(r.x + 10, r.y + 10, title_w + 20, 24, theme::palette().canvas_badge_bg);
    ui.text(r.x + 20, r.y + 16, title, theme::palette().canvas_badge_text, 12);

    // 视口顶部右侧的相机速度滑条（共用 HUD 控件，绑定并记录到编辑器设置）。
    if (workbench_.viewportSpeedRect().w > 0 && workbench_.viewportSpeedRect().h > 0) {
        const WorkbenchRect& sr = workbench_.viewportSpeedRect();
        drawCameraSpeedControl(ui, kIdViewportSpeed, sr.x, sr.y, sr.w, sr.h, &session_.class_editor_camera_speed_,
                               tr(Str::SliderCameraSpeed));
    }

    // 组件变换模式按钮：移动 / 旋转 / 缩放（左键在视口中拖动选中组件）。
    const Str mode_labels[3] = {Str::TransformMove, Str::TransformRotate, Str::TransformScale};
    const int mode_ids[3] = {kIdComponentModeMove, kIdComponentModeRotate, kIdComponentModeScale};
    for (int i = 0; i < 3; ++i) {
        const WorkbenchRect& mr = session_.component_mode_rects_[i];
        if (mr.w <= 0 || mr.h <= 0) continue;
        const bool active = static_cast<int>(session_.component_transform_mode_) == i;
        if (ui.button(mode_ids[i], mr.x, mr.y, mr.w, mr.h, tr(mode_labels[i]), active)) {
            session_.component_transform_mode_ = static_cast<TransformMode>(i);
        }
    }
    if (session_.component_transform_mode_ == TransformMode::Move && session_.selected_component_ &&
        workbench_.isRootComponent(session_.selected_component_) && session_.component_mode_rects_[0].w > 0) {
        ui.text(session_.component_mode_rects_[0].x, session_.component_mode_rects_[0].y + session_.component_mode_rects_[0].h + 6,
                tr(Str::ClassEditorRootMoveLocked), theme::palette().text_dim, 11, false,
                std::max(40, r.w - 24));
    }
    if (session_.component_drag_active_) {
        session_.component_gizmo_hover_ = -1;
    }

    // 视口底部右侧的操作提示。
    const char* hint = tr(Str::ClassEditorViewportHint);
    const int hint_w = ui.textWidth(hint, 11);
    const int hint_x = r.x + r.w - hint_w - 26;
    const int hint_y = r.y + r.h - 32;
    if (hint_x > r.x + 120) {
        ui.fill(hint_x, hint_y, hint_w + 16, 22, theme::palette().canvas_badge_bg);
        ui.text(hint_x + 8, hint_y + 4, hint, theme::palette().canvas_badge_text, 11);
    }

    // 视口左下角 XYZ 轴向指示器（共用绘制函数）。
    if (r.w >= 200 && r.h >= 180) {
        drawViewportAxisIndicator(ui, workbench_.previewCamera().view(), ctx_.document.axisMode(), r.x + 54, r.y + r.h - 56, 40, 22.0f,
                                  29.0f);
    }

    // 没有任何组件时在世界根节点位置显示问号占位：投影到屏幕并随相机距离缩放，
    // 使其固定在场景原点而不是始终贴屏幕中心跟随镜头。
    if (session_.template_actor_ && session_.template_actor_->components().empty()) {
        const core::Vec3 anchor = session_.template_actor_->position() + core::Vec3(0.0f, 0.5f, 0.0f);
        const core::Mat4 vp = workbench_.previewCamera().projection() * workbench_.previewCamera().view();
        const core::Vec4 clip = vp * core::Vec4(anchor, 1.0f);
        if (clip.w > 1e-4f) {
            const float ndc_x = clip.x / clip.w;
            const float ndc_y = clip.y / clip.w;
            if (ndc_x >= -1.0f && ndc_x <= 1.0f && ndc_y >= -1.0f && ndc_y <= 1.0f) {
                const float dist = core::length(anchor - workbench_.previewCamera().position());
                const float tan_half =
                    std::tan(workbench_.previewCamera().fov_y_deg * 0.5f * 3.14159265358979323846f / 180.0f);
                const float pixels_per_unit =
                    (static_cast<float>(r.h) * 0.5f) / std::max(0.001f, tan_half * std::max(0.01f, dist));
                const int mark_size = std::clamp(static_cast<int>(1.6f * pixels_per_unit), 18, 140);
                const int center_x = r.x + static_cast<int>((ndc_x * 0.5f + 0.5f) * static_cast<float>(r.w));
                const int center_y = r.y + static_cast<int>((0.5f - ndc_y * 0.5f) * static_cast<float>(r.h));
                const char* mark = "?";
                const int mark_w = ui.textWidth(mark, mark_size, true);
                const int mark_x = center_x - mark_w / 2;
                const int mark_y = center_y - mark_size / 2 - 6;
                if (mark_x + mark_w >= r.x && mark_x < r.x + r.w && mark_y >= r.y && mark_y + mark_size <= r.y + r.h) {
                    ui.text(mark_x, mark_y, mark, theme::palette().text_bright, mark_size, true);
                    const char* empty_label = tr(Str::ClassEditorEmptyRoot);
                    const int label_w = ui.textWidth(empty_label, 12);
                    ui.text(center_x - label_w / 2, mark_y + mark_size + 6, empty_label,
                            theme::palette().text_dim, 12);
                }
            }
        }
    }
}



void ClassEditorContextMenuView::drawSelf(core::Ui& ui) {
    if (!session_.context_menu_open_ || !session_.template_actor_) return;
    if (session_.context_root_) {
        if (workbench_.classReadOnly() || !session_.template_actor_->components().empty()) {
            session_.context_menu_open_ = false;
            session_.context_submenu_open_ = false;
            session_.context_root_ = false;
            return;
        }
    } else if (!session_.context_component_ || !workbench_.componentInTemplate(session_.context_component_) || workbench_.classReadOnly()) {
        session_.context_menu_open_ = false;
        session_.context_submenu_open_ = false;
        session_.context_root_ = false;
        session_.context_component_ = nullptr;
        return;
    }

    auto pointInside = [](const WorkbenchRect& rect, int x, int y) {
        return x >= rect.x && y >= rect.y && x < rect.x + rect.w && y < rect.y + rect.h;
    };
    const int screen_w = ctx_.window.width();
    const int screen_h = ctx_.window.height();
    const bool root_target = session_.context_root_;
    core::Component* target = session_.context_component_;
    const bool target_locked = !root_target && target != nullptr && workbench_.isComponentLocked(target);
    const int item_count = root_target ? 1 : (target_locked ? 1 : kContextMenuItems);
    const WorkbenchRect menu = contextMenuRect(screen_w, screen_h, session_.context_menu_x_, session_.context_menu_y_, item_count);
    const core::MouseState& mouse = ctx_.input.mouse;

    ui.fill(menu.x + 2, menu.y + 2, menu.w, menu.h, theme::palette().popup_shadow);
    ui.fill(menu.x, menu.y, menu.w, menu.h, theme::palette().panel_bg_soft);
    ui.stroke(menu.x, menu.y, menu.w, menu.h, theme::palette().panel_border);
    ui.blockRect(menu.x, menu.y, menu.w, menu.h);

    int action = 0;
    int iy = menu.y + 6;

    // 顶层“添加组件”项：悬停/点击展开子菜单。
    const int add_row_y = iy;
    const WorkbenchRect add_row{menu.x + 6, iy, menu.w - 12, 24};
    const bool add_hovered = pointInside(add_row, mouse.x, mouse.y);
    if (ui.isInputPhase() && add_hovered) session_.context_submenu_open_ = true;
    if (ui.button(kIdCtxAddMenu, add_row.x, add_row.y, add_row.w, add_row.h,
                  tr(Str::ClassEditorAddComponent), session_.context_submenu_open_)) {
        session_.context_submenu_open_ = true;
    }
    const char* submenu_arrow = ">";
    const int arrow_w = ui.textWidth(submenu_arrow, 12, true);
    ui.text(add_row.x + add_row.w - arrow_w - 6, iy + 5, submenu_arrow, theme::palette().text_dim, 12, true);
    iy += kContextMenuItemHeight;

    if (!root_target && !target_locked) {
        if (ui.button(kIdCtxDelete, menu.x + 6, iy, menu.w - 12, 24, tr(Str::ClassEditorRemoveComponent))) {
            action = 1;
        }
        iy += kContextMenuItemHeight;
    }

    if (session_.context_submenu_open_) {
        const WorkbenchRect submenu =
            contextSubmenuRect(screen_w, screen_h, menu, add_row_y, kSearchCatalogCount);
        ui.fill(submenu.x + 2, submenu.y + 2, submenu.w, submenu.h, theme::palette().popup_shadow);
        ui.fill(submenu.x, submenu.y, submenu.w, submenu.h, theme::palette().panel_bg_soft);
        ui.stroke(submenu.x, submenu.y, submenu.w, submenu.h, theme::palette().panel_border);
        ui.blockRect(submenu.x, submenu.y, submenu.w, submenu.h);
        int sy = submenu.y + 6;
        for (int i = 0; i < kSearchCatalogCount; ++i) {
            if (ui.button(kIdCtxAddSubItemBase + i, submenu.x + 6, sy, submenu.w - 12, 24,
                          searchEntryLabel(kSearchCatalog[i]))) {
                action = 100 + i;
            }
            sy += kContextMenuItemHeight;
        }
    }

    if (action == 0) return;
    session_.context_menu_open_ = false;
    session_.context_submenu_open_ = false;
    session_.context_root_ = false;
    session_.context_component_ = nullptr;
    if (action >= 100) {
        const int index = action - 100;
        if (index >= 0 && index < kSearchCatalogCount) {
            session_.component_search_.clear();
                    workbench_.addComponentOfKind(kSearchCatalog[index].kind, root_target ? nullptr : target);
        }
    } else if (action == 1 && target) {
        workbench_.removeComponentSubtree(target);
    }
}




ClassEditorBasicParamsView::ClassEditorBasicParamsView(EditorViewContext ctx, ClassEditorSession& session,
                                                       ClassEditorWorkbench& workbench)
    : ctx_(ctx), session_(session), workbench_(workbench) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(40.0f);
    scroll_view_->setContentPainter([this](core::Ui& ui, int x, int y, int w, int h, float scroll) {
        drawContent(ui, x, y, w, h, scroll);
    });
}

void ClassEditorBasicParamsView::resetScroll() {
    if (scroll_view_) scroll_view_->resetScroll();
}

ClassEditorComponentParamsView::ClassEditorComponentParamsView(EditorViewContext ctx, ClassEditorSession& session,
                                                               ClassEditorWorkbench& workbench)
    : ctx_(ctx), session_(session), workbench_(workbench) {
    scroll_view_ = static_cast<core::UiScrollView*>(addChild(std::make_unique<core::UiScrollView>()));
    scroll_view_->setRowStep(40.0f);
    scroll_view_->setContentPainter([this](core::Ui& ui, int x, int y, int w, int h, float scroll) {
        drawContent(ui, x, y, w, h, scroll);
    });
}

void ClassEditorComponentParamsView::resetScroll() {
    if (scroll_view_) scroll_view_->resetScroll();
}

void ClassEditorBasicParamsView::drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                                  int viewport_h, float scroll) {
    const bool read_only = workbench_.classReadOnly();
    const bool defaults_editable = workbench_.classDefaultsEditable();
    const int cx = viewport_x + 12;
    const int top = viewport_y;
    const int bottom = viewport_y + viewport_h;
    const int inner_w = std::max(60, viewport_w - 38);
    int cy = top - static_cast<int>(scroll);
    auto visible = [&](int y, int h) { return y + h > top && y < bottom; };
    auto label = [&](int y, const char* text) {
        if (visible(y, 16)) ui.text(cx, y, text, theme::palette().text_dim, 11);
    };

    label(cy + 2, tr(Str::ClassEditorClassName));
    cy += 16;
    if (visible(cy, 20)) {
        if (workbench_.classCustom() && !read_only) {
            if (ui.textField(kIdClassName, cx, cy, inner_w, 20, &session_.class_name_)) {
                if (session_.template_actor_->name() != session_.class_name_) {
                    workbench_.pushUndo(Str::UndoClassDefaultParam);
                    session_.template_actor_->setName(session_.class_name_);
                }
            }
        } else {
            ui.text(cx, cy + 3, session_.class_name_.c_str(), theme::palette().text, 12);
        }
    }
    cy += 26;

    label(cy + 2, tr(Str::ClassEditorClassType));
    cy += 16;
    if (visible(cy, 18)) ui.text(cx, cy + 1, session_.class_type_key_.c_str(), theme::palette().text, 12);
    cy += 24;

    label(cy + 2, tr(Str::ClassEditorDefaultScale));
    cy += 16;
    const int fw = std::max(24, (inner_w - 12) / 3);
    if (visible(cy, 18)) {
        const core::Vec3 user_scale = core::axisScaleFromInternal(ctx_.document.axisMode(), session_.template_actor_->scale());
        if (defaults_editable) {
            session_.basic_scale_[0] = user_scale.x;
            session_.basic_scale_[1] = user_scale.y;
            session_.basic_scale_[2] = user_scale.z;
            bool changed = false;
            for (int i = 0; i < 3; ++i) {
                if (ui.numberField(kIdBasicScale + i, cx + i * (fw + 6), cy, fw, &session_.basic_scale_[i], 0.05f, 200.0f, "",
                                   core::toRgba(transformGizmoAxisColor(i)))) {
                    changed = true;
                }
            }
            if (changed) {
                const core::Vec3 target_scale = core::axisScaleToInternal(
                    ctx_.document.axisMode(), core::Vec3(session_.basic_scale_[0], session_.basic_scale_[1], session_.basic_scale_[2]));
                if (core::length(target_scale - session_.template_actor_->scale()) > 1e-6f) {
                    workbench_.pushUndo(Str::UndoClassDefaultParam);
                    session_.template_actor_->setScale(target_scale);
        workbench_.updatePreviewBounds(false);
                }
            }
        } else {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%.2f   %.2f   %.2f", static_cast<double>(user_scale.x),
                          static_cast<double>(user_scale.y), static_cast<double>(user_scale.z));
            ui.text(cx, cy + 1, buf, theme::palette().text, 12);
        }
    }
    cy += 24;

    ui.header(cx, cy + 2, inner_w, tr(Str::PhysicsBodyHeader));
    cy += 22;
    if (defaults_editable) {
        if (visible(cy, 18)) {
            bool enabled = session_.template_actor_->physics().enabled;
            if (ui.checkbox(kIdBasicPhys, cx, cy, inner_w, tr(Str::PhysicsEnable), &enabled)) {
                if (session_.template_actor_->physics().enabled != enabled) {
                    workbench_.pushUndo(Str::UndoClassDefaultParam);
                    session_.template_actor_->physics().enabled = enabled;
                }
            }
        }
        cy += 22;
        if (visible(cy, 22)) {
            const Str motion_labels[3] = {Str::PhysicsMotionStatic, Str::PhysicsMotionDynamic,
                                          Str::PhysicsMotionKinematic};
            const int bw = std::max(30, (inner_w - 12) / 3);
            for (int i = 0; i < 3; ++i) {
                const bool active = static_cast<int>(session_.template_actor_->physics().motion) == i;
                if (ui.button(kIdBasicMotion + i, cx + i * (bw + 6), cy, bw, 22, tr(motion_labels[i]), active)) {
                    if (static_cast<int>(session_.template_actor_->physics().motion) != i) {
                        workbench_.pushUndo(Str::UndoClassDefaultParam);
                        session_.template_actor_->physics().motion = static_cast<core::ActorMotionType>(i);
                    }
                }
            }
        }
        cy += 28;
        if (visible(cy, 18)) {
            bool manual = session_.template_actor_->physics().manual_mass;
            if (ui.checkbox(kIdBasicManualMass, cx, cy, inner_w, tr(Str::PhysicsManualMass), &manual)) {
                if (session_.template_actor_->physics().manual_mass != manual) {
                    workbench_.pushUndo(Str::UndoClassDefaultParam);
                    session_.template_actor_->physics().manual_mass = manual;
                }
            }
        }
        cy += 22;
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, tr(Str::PhysicsMass), theme::palette().text_dim, 11);
            float mass = session_.template_actor_->physics().manual_mass ? session_.template_actor_->physics().mass : 0.0f;
            if (ui.numberField(kIdBasicMass, cx + 76, cy, std::max(30, inner_w - 76), &mass, 0.0f, 1000000.0f)) {
                if (!session_.template_actor_->physics().manual_mass ||
                    std::fabs(session_.template_actor_->physics().mass - mass) > 1e-6f) {
                    workbench_.pushUndo(Str::UndoClassDefaultParam);
                    session_.template_actor_->physics().manual_mass = true;
                    session_.template_actor_->physics().mass = mass;
                }
            }
        }
        cy += 24;
    } else {
        const core::ActorPhysics& physics = session_.template_actor_->physics();
        auto read_only_row = [&](Str label_id, const std::string& value) {
            if (visible(cy, 20)) {
                ui.text(cx, cy + 1, tr(label_id), theme::palette().text_dim, 11);
                ui.text(cx + 86, cy + 1, value.c_str(), theme::palette().text, 12, false,
                        std::max(20, inner_w - 86));
            }
            cy += 22;
        };
        const Str motion_labels[3] = {Str::PhysicsMotionStatic, Str::PhysicsMotionDynamic, Str::PhysicsMotionKinematic};
        const int motion_index = std::clamp(static_cast<int>(physics.motion), 0, 2);
        const char* on_text = tr(Str::GraphicsOn);
        const char* off_text = tr(Str::GraphicsOff);
        read_only_row(Str::PhysicsEnable, physics.enabled ? on_text : off_text);
        read_only_row(Str::ClassEditorMotionType, tr(motion_labels[motion_index]));
        read_only_row(Str::PhysicsManualMass, physics.manual_mass ? on_text : off_text);
        char mass_buf[64];
        std::snprintf(mass_buf, sizeof(mass_buf), "%.2f",
                      static_cast<double>(physics.manual_mass ? physics.mass : 0.0f));
        read_only_row(Str::PhysicsMass, mass_buf);
        if (visible(cy, 16)) {
            ui.text(cx, cy + 2, tr(Str::ClassEditorReadOnlyBasic), theme::palette().text_faint, 11, false, inner_w);
        }
        cy += 22;
    }

    session_.basic_content_height_ = std::max(0, (cy + static_cast<int>(scroll)) - top);
    if (scroll_view_) {
        scroll_view_->setContentHeight(static_cast<float>(std::max(session_.basic_content_height_, viewport_h)));
    }
}



void ClassEditorComponentParamsView::drawLockedParams(core::Ui& ui) {
    const WorkbenchRect r{x(), y(), width(), height()};
    if (!session_.selected_component_ || !session_.template_actor_) return;
    const int cx = r.x + 12;
    const int inner_w = std::max(60, r.w - 24);
    const int top = r.y + 36;
    const int bottom = r.y + r.h - 8;
    if (bottom - top < 8) return;

    const bool inherited = !workbench_.classReadOnly() &&
                           std::find(session_.inherited_components_.begin(), session_.inherited_components_.end(),
                                     session_.selected_component_) != session_.inherited_components_.end();
    std::string note;
    if (inherited && !session_.base_class_display_.empty()) {
        note = trf(Str::ClassEditorInheritedFrom, session_.base_class_display_.c_str());
    } else {
        note = tr(Str::ClassEditorReadOnlyShort);
    }
    int cy = top + 2;
    ui.text(cx, cy, note.c_str(), theme::palette().warning, 11, false, std::max(20, inner_w));
    cy += 26;

    auto read_only_row = [&](const char* label_text, const std::string& value) {
        if (cy + 20 > bottom) return;
        ui.text(cx, cy + 1, label_text, theme::palette().text_dim, 11);
        ui.text(cx + 86, cy + 1, value.c_str(), theme::palette().text, 12, false, std::max(20, inner_w - 86));
        cy += 22;
    };

    const char* on_text = tr(Str::GraphicsOn);
    const char* off_text = tr(Str::GraphicsOff);
    char buf[192];
    if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(session_.selected_component_)) {
        std::string mesh_label;
        if (mesh->meshAssetId().empty()) {
            mesh_label = primitiveLabel(static_cast<int>(mesh->mesh()));
        } else {
            mesh_label = mesh->meshAssetId();
            for (int i = core::primitiveKindCount(); i < static_cast<int>(session_.mesh_items_asset_paths_.size()); ++i) {
                if (session_.mesh_items_asset_paths_[static_cast<size_t>(i)] == mesh->meshAssetId()) {
                    mesh_label = session_.mesh_items_storage_[static_cast<size_t>(i)];
                    break;
                }
            }
            if (mesh_label == mesh->meshAssetId() && !ctx_.meshes.exists(mesh->meshAssetId())) {
                mesh_label += pick(" [缺失]", " [Missing]");
            }
        }
        read_only_row(tr(Str::ClassEditorMesh), mesh_label);
        if (!mesh->meshAssetId().empty()) read_only_row(pick("引用", "Asset"), mesh->meshAssetId());
        const int slot_count = std::max(1, mesh->materialSlotCount());
        for (int i = 0; i < slot_count; ++i) {
            const core::MaterialSlot* slot = mesh->materialSlot(i);
            if (!slot) slot = &mesh->material;
            const core::MaterialSlot effective =
                i == 0 ? core::effectiveMaterialSlot(*slot, mesh->surface) : *slot;
            const std::string material_id =
                effective.material_id.empty() ? std::string("builtin:default") : effective.material_id;
            const std::string label =
                slot_count > 1 ? std::string(pick("材质槽", "Material Slot")) + " " + std::to_string(i + 1)
                               : std::string(pick("材质", "Material"));
            read_only_row(label.c_str(), material_id);
        }
    } else if (auto* collider = dynamic_cast<core::ColliderComponent*>(session_.selected_component_)) {
        const core::ColliderShape& shape = collider->ensureShape(session_.template_actor_->scale());
        std::snprintf(buf, sizeof(buf), "%s  LOD%d  parts %d  verts %d", core::colliderShapeName(collider->shapeKind()),
                      collider->generatedLod(), static_cast<int>(shape.parts.size()), shape.totalVertexCount());
        read_only_row(tr(Str::ColliderInfo), buf);
        read_only_row(tr(Str::ColliderTrigger), collider->trigger() ? on_text : off_text);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(collider->density()));
        read_only_row(tr(Str::ColliderDensity), buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(collider->frictionStatic()));
        read_only_row(tr(Str::ColliderFrictionStatic), buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(collider->frictionDynamic()));
        read_only_row(tr(Str::ColliderFrictionDynamic), buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(collider->restitution()));
        read_only_row(tr(Str::ColliderRestitution), buf);
        const core::Vec3 offset = collider->localOffset();
        std::snprintf(buf, sizeof(buf), "%.2f, %.2f, %.2f", static_cast<double>(offset.x),
                      static_cast<double>(offset.y), static_cast<double>(offset.z));
        read_only_row(tr(Str::ClassEditorLocalOffset), buf);
    } else if (auto* sound = dynamic_cast<core::SoundSourceComponent*>(session_.selected_component_)) {
        read_only_row(pick("音频", "Audio"),
                      core::isBuiltinAudioReference(sound->audioAsset())
                          ? std::string(pick("内置：", "Built-in: ")) +
                                core::builtinAudioFileName(sound->audioAsset())
                          : sound->audioAsset());
        read_only_row(pick("模式", "Mode"),
                      sound->playbackMode() == core::SoundPlaybackMode::Global ? pick("全局", "Global")
                                                                               : pick("范围", "Range"));
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(sound->volume()));
        read_only_row(pick("音量", "Volume"), buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(sound->pitch()));
        read_only_row(pick("频率", "Pitch"), buf);
    } else if (auto* camera = dynamic_cast<core::CameraComponent*>(session_.selected_component_)) {
        std::snprintf(buf, sizeof(buf), "%.1f°", static_cast<double>(camera->fovDegrees()));
        read_only_row(pick("视场角", "Field of View"), buf);
        std::snprintf(buf, sizeof(buf), "%.2f m", static_cast<double>(camera->nearPlane()));
        read_only_row(pick("近裁剪面", "Near Plane"), buf);
        std::snprintf(buf, sizeof(buf), "%.1f m", static_cast<double>(camera->farPlane()));
        read_only_row(pick("远裁剪面", "Far Plane"), buf);
    } else {
        read_only_row(tr(Str::ClassEditorClassType),
                      session_.selected_component_->typeKey() ? session_.selected_component_->typeKey() : "");
    }
}



void ClassEditorComponentParamsView::drawContent(core::Ui& ui, int viewport_x, int viewport_y, int viewport_w,
                                                      int viewport_h, float scroll) {
    const int cx = viewport_x + 12;
    const int top = viewport_y;
    const int bottom = viewport_y + viewport_h;
    const int inner_w = std::max(60, viewport_w - 38);
    int cy = top - static_cast<int>(scroll);
    auto visible = [&](int y, int h) { return y + h > top && y < bottom; };
    auto label = [&](int y, const char* text) {
        if (visible(y, 16)) ui.text(cx, y, text, theme::palette().text_dim, 11);
    };

    // 所有可编辑组件均可设置局部变换（也可在视口中按移动/旋转/缩放模式左键拖动）。
    const int fw3 = std::max(24, (inner_w - 12) / 3);
    auto transform_row = [&](int id_base, Str label_id, const core::Vec3& value, float lo, float hi,
                             auto apply) {
        label(cy + 2, tr(label_id));
        cy += 16;
        if (visible(cy, 18)) {
            float fields[3] = {value.x, value.y, value.z};
            bool changed = false;
            for (int i = 0; i < 3; ++i) {
                if (ui.numberField(id_base + i, cx + i * (fw3 + 6), cy, fw3, &fields[i], lo, hi, "",
                                   core::toRgba(transformGizmoAxisColor(i)))) {
                    changed = true;
                }
            }
            if (changed) apply(core::Vec3(fields[0], fields[1], fields[2]));
        }
        cy += 24;
    };
    ui.header(cx, cy + 2, inner_w, tr(Str::ClassEditorLocalTransform));
    cy += 20;
    if (workbench_.isRootComponent(session_.selected_component_)) {
        // 根组件固定在 Actor 原点，禁止移动/修改局部偏移。
        label(cy + 2, tr(Str::ClassEditorLocalOffset));
        cy += 16;
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, tr(Str::ClassEditorRootMoveLocked), theme::palette().text_faint, 11, false, inner_w);
        }
        cy += 24;
    } else {
        transform_row(kIdCompOffset, Str::ClassEditorLocalOffset, session_.selected_component_->localOffset(), -100.0f,
                      100.0f, [&](const core::Vec3& value) {
                          if (core::length(value - session_.selected_component_->localOffset()) <= 1e-6f) return;
                          workbench_.pushUndo(Str::UndoClassTransform);
                          session_.selected_component_->setLocalOffset(value);
                      });
    }
    {
        const core::Vec3d rotation = session_.selected_component_->localRotationDegrees();
        const core::Vec3 degrees(static_cast<float>(rotation.x), static_cast<float>(rotation.y),
                                 static_cast<float>(rotation.z));
        transform_row(kIdCompRotation, Str::ClassEditorLocalRotation, degrees, -360.0f, 360.0f,
                      [&](const core::Vec3& value) {
                          const core::Vec3d current = session_.selected_component_->localRotationDegrees();
                          if (std::fabs(value.x - current.x) <= 1e-6 &&
                              std::fabs(value.y - current.y) <= 1e-6 &&
                              std::fabs(value.z - current.z) <= 1e-6) {
                              return;
                          }
                          workbench_.pushUndo(Str::UndoClassTransform);
                          session_.selected_component_->setLocalRotationDegrees(core::Vec3d(value.x, value.y, value.z));
                      });
    }
    transform_row(kIdCompScale, Str::ClassEditorLocalScale, session_.selected_component_->localScale(), 0.01f, 100.0f,
                  [&](const core::Vec3& value) {
                      const core::Vec3 target(std::max(0.01f, value.x), std::max(0.01f, value.y),
                                              std::max(0.01f, value.z));
                      if (core::length(target - session_.selected_component_->localScale()) <= 1e-6f) return;
                      workbench_.pushUndo(Str::UndoClassTransform);
                      session_.selected_component_->setLocalScale(target);
                  });
    cy += 6;

    if (auto* mesh = dynamic_cast<core::StaticMeshComponent*>(session_.selected_component_)) {
        auto currentChoice = [&]() -> int {
            if (mesh->meshAssetId().empty()) {
                const int kind = static_cast<int>(mesh->mesh());
                return kind >= 0 && kind < core::primitiveKindCount() ? kind : 0;
            }
            for (int i = core::primitiveKindCount(); i < static_cast<int>(session_.mesh_items_asset_paths_.size()); ++i) {
                if (session_.mesh_items_asset_paths_[static_cast<size_t>(i)] == mesh->meshAssetId()) return i;
            }
            return -1;
        };
        int current_choice = currentChoice();
        const int mesh_kind = static_cast<int>(mesh->mesh());
        if (session_.mesh_dropdown_synced_kind_ != mesh_kind || session_.mesh_dropdown_synced_asset_ != mesh->meshAssetId() ||
            session_.mesh_dropdown_synced_revision_ != session_.mesh_items_revision_) {
            session_.mesh_dropdown_synced_kind_ = mesh_kind;
            session_.mesh_dropdown_synced_asset_ = mesh->meshAssetId();
            session_.mesh_dropdown_synced_revision_ = session_.mesh_items_revision_;
            session_.mesh_dropdown_index_ = current_choice;
        }
        if (session_.mesh_dropdown_index_ >= 0 && session_.mesh_dropdown_index_ < static_cast<int>(session_.mesh_items_storage_.size()) &&
            session_.mesh_dropdown_index_ != current_choice) {
            if (session_.mesh_dropdown_index_ < core::primitiveKindCount()) {
                const auto kind = static_cast<core::PrimitiveKind>(session_.mesh_dropdown_index_);
                if (!(mesh->meshAssetId().empty() && mesh->mesh() == kind)) {
                    workbench_.pushUndo(Str::UndoClassComponentParam);
                    mesh->setMesh(kind);
        workbench_.updatePreviewBounds(false);
                }
            } else {
                const std::string path = session_.mesh_items_asset_paths_[static_cast<size_t>(session_.mesh_dropdown_index_)];
                std::string error;
                workbench_.pushUndo(Str::UndoClassComponentParam);
                if (!ctx_.document.world_.setMeshAsset(*mesh, path, &error)) {
                    ctx_.status.setStatusTransient(
                        std::string(pick("网格加载失败：", "Mesh load failed: ")) + error, 5.0f);
                } else {
        workbench_.updatePreviewBounds(false);
                }
            }
            current_choice = currentChoice();
            session_.mesh_dropdown_synced_kind_ = static_cast<int>(mesh->mesh());
            session_.mesh_dropdown_synced_asset_ = mesh->meshAssetId();
            session_.mesh_dropdown_synced_revision_ = session_.mesh_items_revision_;
            session_.mesh_dropdown_index_ = current_choice;
        }
        if (session_.mesh_dropdown_index_ < -1 || session_.mesh_dropdown_index_ >= static_cast<int>(session_.mesh_items_storage_.size())) {
            session_.mesh_dropdown_index_ = current_choice;
        }
        std::string current_label;
        if (session_.mesh_dropdown_index_ >= 0 && session_.mesh_dropdown_index_ < static_cast<int>(session_.mesh_items_storage_.size())) {
            current_label = session_.mesh_items_storage_[static_cast<size_t>(session_.mesh_dropdown_index_)];
        } else if (!mesh->meshAssetId().empty()) {
            current_label = mesh->meshAssetId();
            if (!ctx_.meshes.exists(mesh->meshAssetId())) current_label += pick(" [缺失]", " [Missing]");
        } else {
            current_label = primitiveLabel(static_cast<int>(mesh->mesh()));
        }
        const int label_w = 64;
        const int field_x = cx + label_w;
        const int fields_w = std::max(40, inner_w - label_w);
        if (visible(cy, 22)) {
            ui.text(cx, cy + 4, tr(Str::ClassEditorMesh), theme::palette().text_dim, 11, false, label_w - 4);
            ui.searchableDropdown(kIdMeshDropdown, field_x, cy, fields_w, 22, current_label.c_str(),
                                  session_.mesh_items_search_, &session_.mesh_dropdown_index_, &session_.mesh_search_,
                                  pick("搜索内置图元或项目网格体...", "Search built-in or project meshes..."), {},
                                  session_.mesh_items_storage_, session_.mesh_items_details_);
        }
        cy += 26;
        if (!mesh->meshAssetId().empty()) {
            if (visible(cy, 18)) {
                ui.text(cx, cy + 1, pick("引用", "Asset"), theme::palette().text_dim, 11, false, label_w - 4);
                ui.text(field_x, cy + 1, mesh->meshAssetId().c_str(), theme::palette().accent, 11, false, fields_w);
            }
            cy += 22;
        }
        const int slot_count = std::max(1, mesh->materialSlotCount());
        workbench_.refreshMaterialItems();
        if (session_.material_dropdown_indices_.size() != static_cast<size_t>(slot_count)) {
            session_.material_dropdown_indices_.resize(static_cast<size_t>(slot_count), 0);
            session_.material_synced_ids_.resize(static_cast<size_t>(slot_count));
        }
        for (int slot = 0; slot < slot_count; ++slot) {
            core::MaterialSlot* material_slot = mesh->materialSlot(slot);
            if (!material_slot) material_slot = &mesh->material;
            const core::MaterialSlot material =
                slot == 0 ? core::effectiveMaterialSlot(*material_slot, mesh->surface) : *material_slot;
            const size_t slot_array_index = static_cast<size_t>(slot);
            if (session_.material_synced_ids_[slot_array_index] != material.material_id) {
                session_.material_synced_ids_[slot_array_index] = material.material_id;
                session_.material_dropdown_indices_[slot_array_index] = 0;
                for (int i = 0; i < static_cast<int>(session_.material_items_ids_.size()); ++i) {
                    if (session_.material_items_ids_[static_cast<size_t>(i)] == material.material_id) {
                        session_.material_dropdown_indices_[slot_array_index] = i;
                        break;
                    }
                }
            }
            if (visible(cy, 22)) {
                const std::string slot_label =
                    slot_count == 1 ? std::string(pick("材质", "Material"))
                                    : (std::string(pick("材质槽 ", "Slot ")) + std::to_string(slot + 1));
                ui.text(cx, cy + 4, slot_label.c_str(), theme::palette().text_dim, 11, false, label_w - 4);
                ui.dropdown(kIdMeshMaterialBase + slot, field_x, cy, fields_w, 22, session_.material_items_ptrs_.data(),
                            static_cast<int>(session_.material_items_ptrs_.size()),
                            &session_.material_dropdown_indices_[slot_array_index]);
                if (session_.material_dropdown_indices_[slot_array_index] >= 0 &&
                    session_.material_dropdown_indices_[slot_array_index] < static_cast<int>(session_.material_items_ids_.size())) {
                    const std::string& chosen =
                        session_.material_items_ids_[static_cast<size_t>(session_.material_dropdown_indices_[slot_array_index])];
                    if (chosen != material.material_id) {
                        workbench_.pushUndo(Str::UndoClassComponentParam);
                        material_slot->material_id = chosen;
                        material_slot->clearOverrides();
                        if (slot == 0) mesh->surface = core::Surface();
                        session_.material_synced_ids_[slot_array_index] = chosen;
                        ctx_.materials.materials_.touch();
                    }
                }
            }
            cy += 26;
        }
    } else if (auto* collider = dynamic_cast<core::ColliderComponent*>(session_.selected_component_)) {
        const core::ColliderShape& shape = collider->ensureShape(session_.template_actor_->scale());
        char info[224];
        std::snprintf(info, sizeof(info), "%s  LOD%d  parts %d  verts %d  layer %u  mask 0x%08X",
                      core::colliderShapeName(collider->shapeKind()), collider->generatedLod(),
                      static_cast<int>(shape.parts.size()), shape.totalVertexCount(), collider->layer(),
                      collider->mask());
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, info, theme::palette().text_dim, 11, false, inner_w);
        }
        cy += 24;
        label(cy + 2, pick("基础形状", "Base Shape"));
        cy += 18;
        const core::ColliderShapePreset presets[5] = {
            core::ColliderShapePreset::Auto, core::ColliderShapePreset::Box, core::ColliderShapePreset::Capsule,
            core::ColliderShapePreset::Sphere, core::ColliderShapePreset::Cylinder};
        const Str shape_labels[5] = {Str::ColliderShapeAuto, Str::ColliderShapeBox, Str::ColliderShapeCapsule,
                                     Str::ColliderShapeSphere, Str::ColliderShapeCylinder};
        for (int i = 0; i < 5; ++i) session_.collider_shape_items_[i] = tr(shape_labels[i]);
        int current_shape_index = 0;
        for (int i = 0; i < 5; ++i) {
            if (presets[i] == collider->shapePreset()) {
                current_shape_index = i;
                break;
            }
        }
        const int preset_value = static_cast<int>(collider->shapePreset());
        if (session_.collider_shape_component_ != collider ||
            session_.collider_shape_synced_preset_ != preset_value) {
            session_.collider_shape_component_ = collider;
            session_.collider_shape_index_ = current_shape_index;
            session_.collider_shape_synced_preset_ = preset_value;
        }
        if (visible(cy, 24)) {
            ui.dropdown(kIdColShapeBase, cx, cy, inner_w, 24, session_.collider_shape_items_, 5,
                        &session_.collider_shape_index_);
            const int chosen = session_.collider_shape_index_;
            if (chosen >= 0 && chosen < 5 && presets[chosen] != collider->shapePreset()) {
                workbench_.pushUndo(Str::UndoClassComponentParam);
                collider->setShapePreset(presets[chosen]);
                session_.collider_shape_synced_preset_ = static_cast<int>(presets[chosen]);
            }
        }
        cy += 30;
        if (visible(cy, 18)) {
            bool value = collider->trigger();
            if (ui.checkbox(kIdColTrigger, cx, cy, inner_w, tr(Str::ColliderTrigger), &value)) {
                if (value != collider->trigger()) {
                    workbench_.pushUndo(Str::UndoClassComponentParam);
                    collider->setTrigger(value);
                }
            }
        }
        cy += 22;
        auto slider_row = [&](int id, Str label_id, float lo, float hi, float current, auto apply) {
            if (!visible(cy, 26)) {
                cy += 28;
                return;
            }
            float value = current;
            if (ui.slider(id, cx, cy, inner_w, 26, tr(label_id), &value, lo, hi) &&
                std::fabs(value - current) > 1e-6f) {
                workbench_.pushUndo(Str::UndoClassComponentParam);
                apply(value);
            }
            cy += 28;
        };
        slider_row(kIdColDensity, Str::ColliderDensity, 0.0f, 5000.0f, collider->density(),
                   [&](float value) { collider->setDensity(value); });
        slider_row(kIdColFrictionStatic, Str::ColliderFrictionStatic, 0.0f, 1.5f, collider->frictionStatic(),
                   [&](float value) { collider->setFrictionStatic(value); });
        slider_row(kIdColFrictionDynamic, Str::ColliderFrictionDynamic, 0.0f, 1.5f, collider->frictionDynamic(),
                   [&](float value) { collider->setFrictionDynamic(value); });
        slider_row(kIdColRestitution, Str::ColliderRestitution, 0.0f, 1.0f, collider->restitution(),
                   [&](float value) { collider->setRestitution(value); });
    } else if (auto* sound = dynamic_cast<core::SoundSourceComponent*>(session_.selected_component_)) {
        label(cy + 2, pick("音频", "Audio"));
        cy += 16;
        const std::vector<AudioAssetChoice> choices = ctx_.audios.audioChoices();
        std::vector<std::string> choice_labels;
        std::vector<std::string> choice_names;
        std::vector<std::string> choice_details;
        choice_labels.reserve(choices.size());
        choice_names.reserve(choices.size());
        choice_details.reserve(choices.size());
        for (const AudioAssetChoice& choice : choices) {
            choice_labels.push_back(choice.label);
            choice_names.push_back(choice.name);
            choice_details.push_back(choice.detail);
        }
        if (session_.sound_audio_synced_ref_ != sound->audioAsset()) {
            session_.sound_audio_synced_ref_ = sound->audioAsset();
            session_.sound_audio_index_ = -1;
            for (int i = 0; i < static_cast<int>(choices.size()); ++i) {
                if (choices[static_cast<size_t>(i)].reference == sound->audioAsset()) {
                    session_.sound_audio_index_ = i;
                    break;
                }
            }
        }
        if (visible(cy, 24)) {
            const std::string current_label = ctx_.audios.audioAssetLabel(sound->audioAsset());
            EditorViewContext* preview_ctx = &ctx_;
            ui.searchableDropdown(ui_id_ranges::kClassBasic.control(5600), cx, cy, inner_w, 24, current_label.c_str(), choice_labels,
                                  &session_.sound_audio_index_, &session_.sound_audio_search_, pick("搜索音频...", "Search audio..."),
                                  [preview_ctx](int index) {
                                      if (index < 0) {
                                          preview_ctx->audios.stopPreview();
                                          return;
                                      }
                                      std::string error;
                                      if (!preview_ctx->audios.previewChoice(index, &error)) {
                                          preview_ctx->status.setStatusTransient(
                                              std::string(pick("试听失败：", "Preview failed: ")) + error, 4.0f);
                                      }
                                  },
                                  choice_names, choice_details);
        }
        if (session_.sound_audio_index_ >= 0 && session_.sound_audio_index_ < static_cast<int>(choices.size()) &&
            choices[static_cast<size_t>(session_.sound_audio_index_)].reference != sound->audioAsset()) {
            workbench_.pushUndo(Str::UndoClassComponentParam);
            sound->setAudioAsset(choices[static_cast<size_t>(session_.sound_audio_index_)].reference);
            session_.sound_audio_synced_ref_ = sound->audioAsset();
        }
        cy += 30;
        label(cy + 2, pick("播放模式", "Playback Mode"));
        cy += 16;
        if (visible(cy, 24)) {
            const int half = (inner_w - 6) / 2;
            if (ui.button(ui_id_ranges::kClassBasic.control(5601), cx, cy, half, 24, pick("全局", "Global"),
                          sound->playbackMode() == core::SoundPlaybackMode::Global)) {
                if (sound->playbackMode() != core::SoundPlaybackMode::Global) {
                    workbench_.pushUndo(Str::UndoClassComponentParam);
                    sound->setPlaybackMode(core::SoundPlaybackMode::Global);
                }
            }
            if (ui.button(ui_id_ranges::kClassBasic.control(5602), cx + half + 6, cy, inner_w - half - 6, 24, pick("范围", "Range"),
                          sound->playbackMode() == core::SoundPlaybackMode::Range)) {
                if (sound->playbackMode() != core::SoundPlaybackMode::Range) {
                    workbench_.pushUndo(Str::UndoClassComponentParam);
                    sound->setPlaybackMode(core::SoundPlaybackMode::Range);
                }
            }
        }
        cy += 30;
        auto slider_row = [&](int id, const char* text, float lo, float hi, float current, auto apply) {
            if (!visible(cy, 26)) {
                cy += 28;
                return;
            }
            float value = current;
            if (ui.slider(id, cx, cy, inner_w, 26, text, &value, lo, hi) &&
                std::fabs(value - current) > 1e-6f) {
                workbench_.pushUndo(Str::UndoClassComponentParam);
                apply(value);
            }
            cy += 28;
        };
        slider_row(ui_id_ranges::kClassBasic.control(5603), pick("音量", "Volume"), 0.0f, 1.0f, sound->volume(),
                   [&](float value) { sound->setVolume(value); });
        slider_row(ui_id_ranges::kClassBasic.control(5604), pick("起始偏移（秒）", "Start Offset (s)"), 0.0f, 600.0f, sound->startOffset(),
                   [&](float value) { sound->setStartOffset(value); });
        slider_row(ui_id_ranges::kClassBasic.control(5605), pick("启动延迟（秒）", "Start Delay (s)"), 0.0f, 60.0f, sound->startDelay(),
                   [&](float value) { sound->setStartDelay(value); });
        slider_row(ui_id_ranges::kClassBasic.control(5606), pick("频率倍率", "Pitch"), 0.25f, 4.0f, sound->pitch(),
                   [&](float value) { sound->setPitch(value); });
        if (sound->playbackMode() == core::SoundPlaybackMode::Range) {
            slider_row(ui_id_ranges::kClassBasic.control(5607), pick("衰减起点（米）", "Range Start (m)"), 0.0f, 200.0f, sound->minDistance(),
                       [&](float value) { sound->setMinDistance(value); });
            slider_row(ui_id_ranges::kClassBasic.control(5608), pick("最大距离（米）", "Max Distance (m)"), 1.0f, 1000.0f, sound->maxDistance(),
                       [&](float value) { sound->setMaxDistance(value); });
            slider_row(ui_id_ranges::kClassBasic.control(5609), pick("衰减指数", "Attenuation"), 0.1f, 8.0f, sound->attenuationExponent(),
                       [&](float value) { sound->setAttenuationExponent(value); });
        }
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, pick("仅在游玩和调试模式下发声", "Sounds only in Play and Test modes"),
                    theme::palette().text_faint, 11, false, inner_w);
        }
        cy += 24;
    } else {
        if (visible(cy, 18)) {
            ui.text(cx, cy + 1, session_.selected_component_->typeKey() ? session_.selected_component_->typeKey() : "",
                    theme::palette().text, 12, false, inner_w);
        }
        cy += 24;
    }

    cy += 8;
    session_.component_content_height_ = std::max(0, (cy + static_cast<int>(scroll)) - top);
    if (scroll_view_) {
        scroll_view_->setContentHeight(static_cast<float>(std::max(session_.component_content_height_, viewport_h)));
    }
}



}  // namespace editor
}  // namespace cec

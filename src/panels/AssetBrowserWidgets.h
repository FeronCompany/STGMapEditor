#pragma once

#include <string>

#include "editor/AssetThumbnailService.h"

namespace cec {
namespace core {
class Ui;
}
namespace editor {

struct EditorViewContext;

// 绘制内容浏览器资产行，并维护共享的按下行身份。
bool drawAssetBrowserRow(EditorViewContext& ctx, int& pressed_id, core::Ui& ui, int id, int x, int y, int w, int h,
                         const std::string& label, const std::string& tag, bool custom, bool active,
                         bool reserve_thumb = false, const AssetThumbnailService::Cache* thumbnail = nullptr,
                         int label_max_width = 0, bool marquee = false);

// 绘制单条资产删除右键菜单；点击删除时清空 asset_key 并返回 true。
bool drawAssetDeleteMenu(EditorViewContext& ctx, core::Ui& ui, int cx, int top, int cw, int bottom, int menu_x,
                         int menu_y, std::string& asset_key, const char* label, std::string* out_key);

}  // namespace editor
}  // namespace cec

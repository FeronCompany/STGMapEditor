#pragma once

#include "editor/EditorUiIds.h"

namespace cec {
namespace editor {

// 资产浏览器 ID 区间别名：实际区间统一定义在 ui_id_ranges 中。
using AssetBrowserIdRange = UiIdRange;

namespace asset_id_ranges {
constexpr AssetBrowserIdRange kTabShell = ui_id_ranges::kAssetTabShell;
constexpr AssetBrowserIdRange kMaterial = ui_id_ranges::kAssetMaterial;
constexpr AssetBrowserIdRange kMaterialInstance = ui_id_ranges::kAssetMaterialInstance;
constexpr AssetBrowserIdRange kCustomNode = ui_id_ranges::kAssetCustomNode;
constexpr AssetBrowserIdRange kTexture = ui_id_ranges::kAssetTexture;
constexpr AssetBrowserIdRange kMesh = ui_id_ranges::kAssetMesh;
constexpr AssetBrowserIdRange kAudio = ui_id_ranges::kAssetAudio;
constexpr AssetBrowserIdRange kSkeletalMesh = ui_id_ranges::kAssetSkeletalMesh;
constexpr AssetBrowserIdRange kAnimation = ui_id_ranges::kAssetAnimation;
constexpr int kSharedDeleteMenuId = ui_id_ranges::kAssetSharedDeleteMenu;
}  // namespace asset_id_ranges

}  // namespace editor
}  // namespace cec

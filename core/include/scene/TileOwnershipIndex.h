#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "Export.h"

namespace cec {
namespace core {

// 行政区在地块归属索引中的资源类型。
inline constexpr const char* kTileResourceRegion = "region";

// 稳定地块坐标：以初始地图左上角为基准按逻辑地块尺寸划分，扩充或删除边缘地块不会改变既有地块坐标。
struct TileCoord {
    int x = 0;
    int z = 0;
};

inline bool operator<(const TileCoord& a, const TileCoord& b) {
    return a.x != b.x ? a.x < b.x : a.z < b.z;
}

inline bool operator==(const TileCoord& a, const TileCoord& b) { return a.x == b.x && a.z == b.z; }

// 地块归属资源：kind 为资源类型（如 region，未来可扩展 landmark / vegetation），id 为资源编号。
struct TileResourceRef {
    std::string kind;
    int id = 0;
};

inline bool operator<(const TileResourceRef& a, const TileResourceRef& b) {
    return a.kind != b.kind ? a.kind < b.kind : a.id < b.id;
}

inline bool operator==(const TileResourceRef& a, const TileResourceRef& b) {
    return a.kind == b.kind && a.id == b.id;
}

// 删除地块后受影响的资源：fully_removed 表示该资源已没有任何剩余地块。
struct TileResourceImpact {
    TileResourceRef resource;
    bool fully_removed = false;
};

// 地块归属索引：同时维护地块到资源、资源到地块两个方向的查询，供地块删除与后续资源生命周期管理使用。
class CEC_CORE_API TileOwnershipIndex {
public:
    void clear();

    // 登记资源到指定地块；重复登记返回 false。
    bool add(const TileCoord& tile, const std::string& kind, int id);
    // 从指定地块移除一项资源登记。
    bool remove(const TileCoord& tile, const std::string& kind, int id);
    // 移除某个资源的全部地块登记。
    void removeResource(const std::string& kind, int id);
    // 移除某一类资源的全部登记。
    void removeResourceKind(const std::string& kind);

    bool owns(const TileCoord& tile, const std::string& kind, int id) const;
    // 查询指定地块登记的全部资源。
    std::vector<TileResourceRef> resourcesIn(const TileCoord& tile) const;
    // 查询某个资源占用的全部地块。
    std::vector<TileCoord> tilesOf(const std::string& kind, int id) const;

    // 移除一组地块的全部登记，返回受影响资源及其是否已无剩余归属地块。
    std::vector<TileResourceImpact> removeTiles(const std::vector<TileCoord>& tiles);

    size_t tileCount() const { return by_tile_.size(); }
    size_t resourceCount() const { return by_resource_.size(); }

private:
    std::map<TileCoord, std::set<TileResourceRef>> by_tile_;
    std::map<TileResourceRef, std::set<TileCoord>> by_resource_;
};

}  // namespace core
}  // namespace cec

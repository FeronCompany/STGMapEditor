#include "scene/TileOwnershipIndex.h"

#include <algorithm>

namespace cec {
namespace core {

void TileOwnershipIndex::clear() {
    by_tile_.clear();
    by_resource_.clear();
}

bool TileOwnershipIndex::add(const TileCoord& tile, const std::string& kind, int id) {
    if (kind.empty()) return false;
    const TileResourceRef ref{kind, id};
    if (!by_tile_[tile].insert(ref).second) return false;
    by_resource_[ref].insert(tile);
    return true;
}

bool TileOwnershipIndex::remove(const TileCoord& tile, const std::string& kind, int id) {
    const TileResourceRef ref{kind, id};
    auto tile_it = by_tile_.find(tile);
    if (tile_it == by_tile_.end() || tile_it->second.erase(ref) == 0) return false;
    if (tile_it->second.empty()) by_tile_.erase(tile_it);
    auto resource_it = by_resource_.find(ref);
    if (resource_it != by_resource_.end()) {
        resource_it->second.erase(tile);
        if (resource_it->second.empty()) by_resource_.erase(resource_it);
    }
    return true;
}

void TileOwnershipIndex::removeResource(const std::string& kind, int id) {
    const TileResourceRef ref{kind, id};
    auto resource_it = by_resource_.find(ref);
    if (resource_it == by_resource_.end()) return;
    for (const TileCoord& tile : resource_it->second) {
        auto tile_it = by_tile_.find(tile);
        if (tile_it == by_tile_.end()) continue;
        tile_it->second.erase(ref);
        if (tile_it->second.empty()) by_tile_.erase(tile_it);
    }
    by_resource_.erase(resource_it);
}

void TileOwnershipIndex::removeResourceKind(const std::string& kind) {
    std::vector<TileResourceRef> resources;
    for (const auto& entry : by_resource_) {
        if (entry.first.kind == kind) resources.push_back(entry.first);
    }
    for (const TileResourceRef& ref : resources) removeResource(ref.kind, ref.id);
}

bool TileOwnershipIndex::owns(const TileCoord& tile, const std::string& kind, int id) const {
    auto tile_it = by_tile_.find(tile);
    return tile_it != by_tile_.end() && tile_it->second.count(TileResourceRef{kind, id}) != 0;
}

std::vector<TileResourceRef> TileOwnershipIndex::resourcesIn(const TileCoord& tile) const {
    std::vector<TileResourceRef> result;
    auto tile_it = by_tile_.find(tile);
    if (tile_it == by_tile_.end()) return result;
    result.assign(tile_it->second.begin(), tile_it->second.end());
    return result;
}

std::vector<TileCoord> TileOwnershipIndex::tilesOf(const std::string& kind, int id) const {
    std::vector<TileCoord> result;
    auto resource_it = by_resource_.find(TileResourceRef{kind, id});
    if (resource_it == by_resource_.end()) return result;
    result.assign(resource_it->second.begin(), resource_it->second.end());
    return result;
}

std::vector<TileResourceImpact> TileOwnershipIndex::removeTiles(const std::vector<TileCoord>& tiles) {
    std::vector<TileResourceRef> affected;
    for (const TileCoord& tile : tiles) {
        auto tile_it = by_tile_.find(tile);
        if (tile_it == by_tile_.end()) continue;
        for (const TileResourceRef& ref : tile_it->second) {
            auto resource_it = by_resource_.find(ref);
            if (resource_it == by_resource_.end()) continue;
            resource_it->second.erase(tile);
            if (resource_it->second.empty()) by_resource_.erase(resource_it);
            affected.push_back(ref);
        }
        by_tile_.erase(tile_it);
    }
    std::sort(affected.begin(), affected.end());
    affected.erase(std::unique(affected.begin(), affected.end()), affected.end());
    std::vector<TileResourceImpact> impacts;
    impacts.reserve(affected.size());
    for (const TileResourceRef& ref : affected) {
        impacts.push_back(TileResourceImpact{ref, by_resource_.find(ref) == by_resource_.end()});
    }
    return impacts;
}

}  // namespace core
}  // namespace cec

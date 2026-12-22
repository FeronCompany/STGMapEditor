#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "render/GraphicsSettings.h"
#include "render/Material.h"

namespace cec {
namespace core {

struct MaterialParamOverride {
    std::string name;
    Vec4 value = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
};

struct MaterialTextureOverride {
    std::string name;
    std::string path;
};

// 组件/地形上的材质槽：材质引用 + 实例级参数/贴图覆盖（旧档 Surface 迁移后也落在覆盖中）。
struct CEC_CORE_API MaterialSlot {
    std::string material_id;
    std::vector<MaterialParamOverride> params;
    std::vector<MaterialTextureOverride> textures;

    void setParam(const std::string& name, const Vec4& value);
    void setTexture(const std::string& name, const std::string& path);
    const MaterialParamOverride* findParam(const std::string& name) const;
    const MaterialTextureOverride* findTexture(const std::string& name) const;
    void clearOverrides();
};

// 可绑定材质的组件接口：静态网格体 1 槽；后续骨骼网格体按材质段多槽；地形由 World 单独持有槽位。
class CEC_CORE_API MaterialBindable {
public:
    virtual ~MaterialBindable() = default;
    virtual int materialSlotCount() const = 0;
    virtual MaterialSlot* materialSlot(int index) = 0;
    virtual const MaterialSlot* materialSlot(int index) const = 0;
};

struct MaterialTextureBinding {
    std::string path;
    bool srgb = true;
    bool normal_map = false;
};

CEC_CORE_API MaterialSlot convertLegacySurface(const Surface& surface);
CEC_CORE_API MaterialSlot effectiveMaterialSlot(const MaterialSlot& slot, const Surface& legacy);
CEC_CORE_API std::string materialSlotKey(const MaterialSlot& slot);

}  // namespace core
}  // namespace cec

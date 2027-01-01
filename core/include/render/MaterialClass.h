#pragma once

#include <string>

#include "Export.h"

namespace cec {
namespace core {

inline constexpr const char* kMaterialClassKey = "material";
inline constexpr const char* kTerrainMaterialClassKey = "terrain_material";

// 材质类：材质资产的类型基类。当前内置基础材质类与继承自它的地形材质类。
class CEC_CORE_API MaterialClass {
public:
    virtual ~MaterialClass() = default;
    virtual const char* typeKey() const = 0;
    virtual const char* displayName() const = 0;
    virtual const MaterialClass* baseClass() const { return nullptr; }
    // 是否具备地形材质参数（由继承链上的地形材质类提供）。
    virtual bool supportsTerrainParameters() const;
    // 当前类是否继承自指定类（含自身）。
    bool inheritsFrom(const std::string& base_type_key) const;
};

// 地形材质类：继承自材质类，提供雪线、陡峭度等地形材质参数。
class CEC_CORE_API TerrainMaterialClass : public MaterialClass {
public:
    const char* typeKey() const override { return kTerrainMaterialClassKey; }
    const char* displayName() const override { return "Terrain Material"; }
    const MaterialClass* baseClass() const override;
    bool supportsTerrainParameters() const override { return true; }
};

CEC_CORE_API const MaterialClass* findMaterialClass(const std::string& type_key);
CEC_CORE_API std::string materialClassDisplayName(const std::string& type_key);
CEC_CORE_API bool materialClassInheritsFrom(const std::string& type_key, const std::string& base_type_key);

}  // namespace core
}  // namespace cec

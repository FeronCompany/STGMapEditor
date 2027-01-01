#include "render/MaterialClass.h"

namespace cec {
namespace core {

namespace detail_material_class {

class BaseMaterialClass : public MaterialClass {
public:
    const char* typeKey() const override { return kMaterialClassKey; }
    const char* displayName() const override { return "Material"; }
};

const MaterialClass* baseMaterialClass() {
    static const BaseMaterialClass instance;
    return &instance;
}

const MaterialClass* terrainMaterialClass() {
    static const TerrainMaterialClass instance;
    return &instance;
}

}  // namespace detail_material_class
using namespace detail_material_class;

bool MaterialClass::supportsTerrainParameters() const { return inheritsFrom(kTerrainMaterialClassKey); }

bool MaterialClass::inheritsFrom(const std::string& base_type_key) const {
    if (base_type_key.empty()) return false;
    for (const MaterialClass* current = this; current; current = current->baseClass()) {
        if (base_type_key == current->typeKey()) return true;
    }
    return false;
}

const MaterialClass* TerrainMaterialClass::baseClass() const { return findMaterialClass(kMaterialClassKey); }

const MaterialClass* findMaterialClass(const std::string& type_key) {
    if (type_key.empty() || type_key == kMaterialClassKey) return baseMaterialClass();
    if (type_key == kTerrainMaterialClassKey) return terrainMaterialClass();
    return nullptr;
}

std::string materialClassDisplayName(const std::string& type_key) {
    const MaterialClass* material_class = findMaterialClass(type_key);
    return material_class ? material_class->displayName() : std::string(kMaterialClassKey);
}

bool materialClassInheritsFrom(const std::string& type_key, const std::string& base_type_key) {
    const MaterialClass* material_class = findMaterialClass(type_key);
    return material_class && material_class->inheritsFrom(base_type_key);
}

}  // namespace core
}  // namespace cec

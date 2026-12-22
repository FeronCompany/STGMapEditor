#pragma once

#include <array>
#include <iosfwd>
#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"

namespace cec {
namespace core {
class World;
struct ShadeEnv;
struct Light;

struct LightProbe {
    Vec4 diffuse;
    Vec4 faces[6];
};

// 规则网格，坐标按 X、Z、Y 顺序展开，六向辐亮度与漫反射共用采样点。
struct CEC_CORE_API ProbeVolume {
    enum { nx = 9, ny = 4, nz = 9, count = nx * ny * nz };
    Vec3 origin, spacing;
    std::vector<LightProbe> data;
    unsigned long long signature = 0;
    unsigned long long revision = 0;
    bool stale = false;
    bool baking = false;
    int progress = 0;
    void begin(const World& world, Vec3 focus, float radius, bool local = false);
    void advance(const World& world, int budget = 4);
    void cancel();
    void clear();
    bool valid() const { return !stale && data.size() == count; }
    void validate(const World& world);
    Vec3 position(int index) const;
private:
    std::vector<LightProbe> pending_;
    unsigned long long pending_key_ = 0;
    Vec3 next_origin_, next_spacing_, local_center_;
    float local_radius_ = 0;
};

CEC_CORE_API Vec3 temperatureTint(float kelvin);
CEC_CORE_API float physicalIlluminance(float candela, float distance, float radius, float source_radius);
void applyLighting(const World& world, ShadeEnv& env);
void writeLighting(std::ostream& out, const World& world);
bool readLighting(std::istream& in, World& world, int version = 17);

}  // namespace core
}  // namespace cec

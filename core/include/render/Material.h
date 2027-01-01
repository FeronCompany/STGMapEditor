#pragma once

#include <string>
#include <vector>

#include "Export.h"
#include "math/Math.h"
#include "render/MaterialClass.h"

namespace cec {
namespace core {

enum class MaterialBlend { Opaque = 0, Cutout };
enum class MaterialShading { Lit = 0, Unlit };

// 材质节点：位置、类型与节点参数（颜色/数值、参数名、贴图路径等）。
struct MaterialNode {
    int id = 0;
    std::string type;
    float x = 0.0f;
    float y = 0.0f;
    std::string name;
    Vec4 value = Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    std::string texture;
    bool srgb = true;
    bool normal_map = false;
    float channel = 0.0f;
};

// 节点连线：from 节点输出端口（0=主值，1=Alpha）→ to 节点输入端口。
// points 为连线上可选的中继点（按 from→to 顺序），仅影响编辑器走线与持久化，不改变着色器语义。
struct MaterialLink {
    int from_node = 0;
    int from_pin = 0;
    int to_node = 0;
    int to_pin = 0;
    std::vector<Vec2> points;
};

struct MaterialGraph {
    std::vector<MaterialNode> nodes;
    std::vector<MaterialLink> links;
};

// 材质参数覆盖项：供材质槽实例覆盖和材质实例保存开放参数使用。
struct CEC_CORE_API MaterialParamOverride {
    std::string name;
    Vec4 value = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
};

// 纹理槽覆盖项：纹理槽名 → 贴图相对路径（支持 #normal/#roughness 层后缀）。
struct MaterialTextureOverride {
    std::string name;
    std::string path;
};

// 材质资产：渲染状态 + 节点图；id 为 builtin:<key>、project:<name> 或 instance:<name>。
struct CEC_CORE_API MaterialAsset {
    std::string id;
    std::string name;
    // 材质类（如 material / terrain_material）；具体类继承链见 MaterialClass.h。
    std::string material_class = kMaterialClassKey;
    MaterialBlend blend = MaterialBlend::Opaque;
    MaterialShading shading = MaterialShading::Lit;
    bool two_sided = false;
    bool classic = false;  // 旧非 PBR 经典光照兼容标记（内置 classic/terrain 使用）
    MaterialGraph graph;
    // 材质实例：引用基础材质，只保存开放参数 / 纹理槽的覆盖值；graph 为解析后的基础图副本。
    bool is_instance = false;
    std::string base_material_id;
    std::vector<MaterialParamOverride> instance_overrides;
    std::vector<MaterialTextureOverride> instance_texture_overrides;
};

struct MaterialParamInfo {
    std::string name;
    int node_id = 0;
    bool is_color = false;
    Vec4 default_value = Vec4(0.0f, 0.0f, 0.0f, 1.0f);
};

struct MaterialTextureInfo {
    std::string name;
    int node_id = 0;
    std::string path;
    bool srgb = true;
    bool normal_map = false;
};

constexpr int kMaxMaterialParams = 16;
constexpr int kMaxMaterialTextures = 8;

// 节点元数据：输出主节点输入端口（BaseColor/Metallic/Roughness/Occlusion/Emission/Normal/OpacityMask）。
CEC_CORE_API int materialOutputInputCount();
CEC_CORE_API const char* materialOutputInputKey(int index);
CEC_CORE_API int materialNodeInputCount(const std::string& type);
CEC_CORE_API int materialNodeOutputCount(const std::string& type);
CEC_CORE_API bool materialNodeTypeValid(const std::string& type);

CEC_CORE_API const MaterialNode* findMaterialNode(const MaterialAsset& material, int id);
CEC_CORE_API MaterialNode* findMaterialNode(MaterialAsset& material, int id);
CEC_CORE_API const MaterialNode* findMaterialOutput(const MaterialAsset& material);
CEC_CORE_API MaterialNode* findMaterialOutput(MaterialAsset& material);
// 查找指向指定节点输入端口的第一条连线；没有返回 nullptr。
CEC_CORE_API const MaterialLink* findMaterialLink(const MaterialAsset& material, int to_node, int to_pin);

CEC_CORE_API std::vector<MaterialParamInfo> enumerateMaterialParams(const MaterialAsset& material);
CEC_CORE_API std::vector<MaterialTextureInfo> enumerateMaterialTextures(const MaterialAsset& material);
// 将材质实例的 instance_overrides 写回其 graph 中对应参数节点（不改变基础材质）。
CEC_CORE_API void applyMaterialInstanceOverrides(MaterialAsset* material);

// 图校验（输出节点、连线有效性、端口范围、环路、参数/纹理上限）。失败返回 false 并写 error。
CEC_CORE_API bool validateMaterialGraph(const MaterialAsset& material, std::string* error);
// 节点图翻译为运行时编译的像素着色器全文（含预置头）。失败返回空串并写 error。
CEC_CORE_API std::string generateMaterialPixelShader(const MaterialAsset& material, std::string* error);
// 生成编辑器预览用的轻量像素着色器（仅单目标表面着色，不包含完整 PBR/阴影/后期依赖）。
CEC_CORE_API std::string generateMaterialPreviewPixelShader(const MaterialAsset& material, std::string* error);
// 生成镂空材质的阴影裁切着色器（仅求值 OpacityMask）。
CEC_CORE_API std::string generateMaterialShadowShader(const MaterialAsset& material, const std::string& cutoff_param,
                                                     std::string* error);
// 生成动态地形材质像素着色器：layers[0] 为底材，其余按涂抹权重混合（最多 8 层）。
CEC_CORE_API std::string generateTerrainMaterialPixelShader(const std::vector<const MaterialAsset*>& layers,
                                                            std::string* error);
// 将完整 PS_Mesh 材质着色器字节码预编译到磁盘缓存；线程安全，可在加载阶段的并行工作线程中调用。
CEC_CORE_API bool precompileMaterialFullShaderToDisk(const MaterialAsset& material, std::string* error);
// 后台线程编译指定材质的完整 PS_Mesh 字节码到磁盘缓存（同一材质只保留最新任务，用于编辑期异步升级）。
CEC_CORE_API void queueMaterialFullShaderCompile(const MaterialAsset& material);
// 停止并回收后台材质预编译线程；编辑器退出前调用，避免工作线程访问已卸载的注册表。
CEC_CORE_API void shutdownMaterialShaderCompileWorker();
// 等待所有已排队的地形多材质混合着色器后台编译完成（用于测试/截图等需要确定性结果的同步路径）。
CEC_CORE_API void flushTerrainBlendShaderCompiles();
// 将地形多材质混合着色器（按槽位材质组合）预编译到磁盘缓存；线程安全，可在加载阶段并行调用，
// 使之后载入/切换地图时直接命中缓存、立刻显示材质遮罩。
CEC_CORE_API bool precompileTerrainBlendShaderToDisk(const std::vector<const MaterialAsset*>& layers,
                                                     std::string* error);

CEC_CORE_API std::string serializeMaterial(const MaterialAsset& material);
CEC_CORE_API bool parseMaterial(const std::string& text, MaterialAsset* out, std::string* error);

CEC_CORE_API MaterialAsset createDefaultMaterial(const std::string& id, const std::string& name);
CEC_CORE_API MaterialAsset createBuiltinMaterial(const std::string& key);
CEC_CORE_API std::string materialGraphKey(const MaterialAsset& material);
// 材质是否继承自指定材质类（例如 terrain_material），包含其自身与材质实例。
CEC_CORE_API bool materialInheritsClass(const MaterialAsset& material, const std::string& base_type_key);
CEC_CORE_API bool materialSupportsTerrainParameters(const MaterialAsset& material);

}  // namespace core
}  // namespace cec

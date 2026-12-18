#define NOMINMAX
#include <windows.h>
#include <d3d11shader.h>
#include "ShaderManager.h"

#include <cstring>
#include <filesystem>
#include <wrl/client.h>

#include "diagnostics/Log.h"

namespace cec {
namespace core {
namespace detail_shader {

struct Program {
    const char* source;
    const char* entry;
    const char* profile;
    const BYTE* bytes;
    size_t size;
};

#include "ShaderPack.inc"

// 热重载不能改变已有的资源槽和常量布局；接口变化需要同步重建 DLL。
bool compatible(const Program& program, ID3DBlob* blob) {
    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> original, updated;
    if (FAILED(D3DReflect(program.bytes, program.size, IID_PPV_ARGS(&original))) ||
        FAILED(D3DReflect(blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&updated)))) return false;
    D3D11_SHADER_DESC desc = {};
    if (FAILED(updated->GetDesc(&desc))) return false;
    for (UINT i = 0; i < desc.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC a = {}, b = {};
        if (FAILED(updated->GetResourceBindingDesc(i, &b)) || FAILED(original->GetResourceBindingDescByName(b.Name, &a)) ||
            a.Type != b.Type || a.BindPoint != b.BindPoint || a.BindCount != b.BindCount || a.Dimension != b.Dimension) return false;
        if (b.Type != D3D_SIT_CBUFFER) continue;
        auto* before = original->GetConstantBufferByName(b.Name);
        auto* after = updated->GetConstantBufferByName(b.Name);
        D3D11_SHADER_BUFFER_DESC left = {}, right = {};
        if (FAILED(before->GetDesc(&left)) || FAILED(after->GetDesc(&right)) || left.Size != right.Size ||
            left.Variables != right.Variables) return false;
        for (UINT j = 0; j < left.Variables; ++j) {
            D3D11_SHADER_VARIABLE_DESC x = {}, y = {};
            if (FAILED(before->GetVariableByIndex(j)->GetDesc(&x)) || FAILED(after->GetVariableByIndex(j)->GetDesc(&y)) ||
                std::strcmp(x.Name, y.Name) || x.StartOffset != y.StartOffset || x.Size != y.Size) return false;
        }
    }
    return true;
}

}  // namespace detail_shader

bool ShaderManager::load(const char* entry, const char* profile, ID3DBlob** result) const {
    *result = nullptr;
    for (const auto& program : detail_shader::programs) {
        if (std::strcmp(entry, program.entry) || std::strcmp(profile, program.profile)) continue;
        if (directory_.empty()) {
            if (FAILED(D3DCreateBlob(program.size, result))) return false;
            std::memcpy((*result)->GetBufferPointer(), program.bytes, program.size);
            return true;
        }
        const auto path = std::filesystem::u8path(directory_) / program.source;
        Microsoft::WRL::ComPtr<ID3DBlob> error;
        const HRESULT hr = D3DCompileFromFile(path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                              entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, result, &error);
        if (FAILED(hr)) {
            LOG_FILE_ERROR("Shader {} / {}: {}", path.u8string(), entry,
                           error ? static_cast<const char*>(error->GetBufferPointer()) : "source not available");
            return false;
        }
        if (!detail_shader::compatible(program, *result)) {
            LOG_FILE_ERROR("Shader {}: incompatible bindings or constant buffer layout", entry);
            (*result)->Release();
            *result = nullptr;
            return false;
        }
        return true;
    }
    LOG_FILE_ERROR("Missing shader entry {} ({})", entry, profile);
    return false;
}

}  // namespace core
}  // namespace cec

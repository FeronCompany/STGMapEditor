#pragma once

#include <d3dcompiler.h>
#include <string>

namespace cec {
namespace core {

// 默认从 DLL 读取预编译字节码；开发时可显式指定待重载的 HLSL 目录。
class ShaderManager {
public:
    explicit ShaderManager(const std::string& directory = {}) : directory_(directory) {}
    bool load(const char* entry, const char* profile, ID3DBlob** result) const;

private:
    std::string directory_;
};

}  // namespace core
}  // namespace cec

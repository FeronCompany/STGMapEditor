#pragma once

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "ShaderManager.h"

namespace cec {
namespace core {
namespace detail_rasterizergpu {

// 输入为已解析的单采样场景颜色；输出可直接是交换链视口，也可以是离屏纹理。
class GpuOutputPass {
public:
    bool init(ID3D11Device* device, const ShaderManager& shaders) {
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        auto compile = [&](const char* entry, const char* target) {
            return shaders.load(entry, target, blob.ReleaseAndGetAddressOf());
        };
        if (!compile("VS", "vs_5_0") || FAILED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &vs_))) return false;
        if (!compile("Copy", "ps_5_0") || FAILED(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &copy_))) return false;
        if (!compile("Fxaa", "ps_5_0") || FAILED(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &fxaa_))) return false;
        D3D11_SAMPLER_DESC desc = {};
        desc.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        desc.AddressU = desc.AddressV = desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        return SUCCEEDED(device->CreateSamplerState(&desc, &sampler_));
    }

    void draw(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* input, ID3D11RenderTargetView* target,
              int x, int y, int width, int height, bool fxaa, ID3D11PixelShader* custom = nullptr) {
        const D3D11_VIEWPORT viewport = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(width),
                                          static_cast<float>(height), 0.0f, 1.0f};
        ctx->OMSetRenderTargets(1, &target, nullptr);
        ctx->OMSetBlendState(nullptr, nullptr, 0xffffffff);
        ctx->OMSetDepthStencilState(nullptr, 0);
        ctx->RSSetState(nullptr);
        ctx->RSSetViewports(1, &viewport);
        ctx->IASetInputLayout(nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs_.Get(), nullptr, 0);
        ctx->PSSetShader(custom ? custom : fxaa ? fxaa_.Get() : copy_.Get(), nullptr, 0);
        ctx->PSSetShaderResources(0, 1, &input);
        ctx->PSSetSamplers(0, 1, sampler_.GetAddressOf());
        ctx->Draw(3, 0);
        input = nullptr;
        ctx->PSSetShaderResources(0, 1, &input);
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
    }

private:
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> copy_, fxaa_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;
};

}  // namespace detail_rasterizergpu
}  // namespace core
}  // namespace cec

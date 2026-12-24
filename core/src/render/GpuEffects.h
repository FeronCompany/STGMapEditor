#pragma once

#include <array>
#include <unordered_map>

#include "GpuOutputPass.h"
#include "GpuProfiler.h"
#include "render/Lighting.h"
#include "render/Mesh.h"

namespace cec {
namespace core {
namespace detail_rasterizergpu {

class GpuEffects {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    struct Target {
        Ptr<ID3D11Texture2D> tex, resolved;
        Ptr<ID3D11RenderTargetView> rtv;
        Ptr<ID3D11ShaderResourceView> srv;
        bool init(ID3D11Device* dev, D3D11_TEXTURE2D_DESC desc) {
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(dev->CreateTexture2D(&desc,nullptr,&tex)) || FAILED(dev->CreateRenderTargetView(tex.Get(),nullptr,&rtv))) return false;
            if (desc.SampleDesc.Count > 1) {
                desc.SampleDesc.Count = 1;
                if (FAILED(dev->CreateTexture2D(&desc,nullptr,&resolved))) return false;
            }
            return SUCCEEDED(dev->CreateShaderResourceView(resolved ? resolved.Get() : tex.Get(),nullptr,&srv));
        }
    };
    struct Settings { Vec4 options, balance; };
    Ptr<ID3D11Buffer> constants_;
    std::array<Ptr<ID3D11PixelShader>,5> programs_;
    std::array<Target,3> auxiliary_;
    Target scratch_[2], history_[2], display_;
    struct ModelHistory {
        Mat4 model;
        unsigned long long mesh_version;
        const Mesh* mesh;
        int revision;
    };
    std::unordered_map<unsigned long long, ModelHistory> previous_, current_;
    Mat4 last_vp_;
    Vec3 last_eye_, last_dir_;
    int w_ = 0, h_ = 0, index_ = 0, phase_ = 0, debug_ = 0;
    float last_focal_ = 0;
    bool history_valid_ = false;
    GraphicsSettings graphics_;
public:
    static DXGI_FORMAT format(const GraphicsSettings& g) {
        return g.hdr || g.bloom || g.ao != Occlusion::Off || g.contact_shadows || g.aa == AntiAliasing::Taa ||
               g.white_balance != 6500 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_B8G8R8A8_UNORM;
    }
    bool linear() const { return format(graphics_) == DXGI_FORMAT_R16G16B16A16_FLOAT; }
    bool matches(const GraphicsSettings& g) const {
        return w_ > 0 && format(g) == format(graphics_) && graphics_.aa == g.aa && graphics_.ao == g.ao &&
               graphics_.contact_shadows == g.contact_shadows && graphics_.bloom == g.bloom;
    }
    bool init(ID3D11Device* dev, const ShaderManager& source) {
        const char* names[] = {"Ambient","Contact","Temporal","Bloom","Display"};
        for (int j=0; j<5; ++j) {
            Ptr<ID3DBlob> blob;
            if (!source.load(names[j],"ps_5_0",&blob) || FAILED(dev->CreatePixelShader(blob->GetBufferPointer(),
                    blob->GetBufferSize(),nullptr,&programs_[j]))) return false;
        }
        D3D11_BUFFER_DESC desc = {};
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        desc.ByteWidth = sizeof(Settings);
        return SUCCEEDED(dev->CreateBuffer(&desc,nullptr,&constants_));
    }
    void reset() {
        history_valid_ = false;
        previous_.clear(); current_.clear(); phase_=index_=0;
    }
    bool resize(ID3D11Device* dev, D3D11_TEXTURE2D_DESC desc, const GraphicsSettings& g) {
        reset();
        auxiliary_ = {};
        for (auto& t : scratch_) t = {};
        for (auto& t : history_) t = {};
        display_ = {};
        graphics_ = g; w_ = desc.Width; h_ = desc.Height;
        if (!linear()) return true;
        const bool taa = g.aa == AntiAliasing::Taa;
        if ((taa || g.contact_shadows || g.ao != Occlusion::Off || g.hdr) && !auxiliary_[0].init(dev,desc)) return false;
        if ((g.ao != Occlusion::Off || g.hdr) && !auxiliary_[1].init(dev,desc)) return false;
        if (g.contact_shadows && !auxiliary_[2].init(dev,desc)) return false;
        desc.SampleDesc.Count = 1;
        if (g.ao != Occlusion::Off || g.contact_shadows || g.bloom) for (auto& t : scratch_) if (!t.init(dev,desc)) return false;
        if (taa) for (auto& t : history_) if (!t.init(dev,desc)) return false;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        return display_.init(dev,desc);
    }
    template<class Frame> Mat4 begin(ID3D11DeviceContext* ctx, const ShadeEnv& env, const Mat4& view, Mat4 projection, Frame& cb) {
        const auto& g = env.graphics;
        const Vec3 dir(-view.m[2][0],-view.m[2][1],-view.m[2][2]);
        if (debug_ != env.effect_view || dot(dir,last_dir_) < 0.85f || length(last_eye_-env.eye)>12 ||
            std::fabs(last_focal_-projection.m[1][1]) > 0.01f) reset();
        debug_=env.effect_view;
        last_eye_=env.eye; last_dir_=dir; last_focal_=projection.m[1][1];
        graphics_=g;
        cb.effects = Vec4(linear() ? 1.0f : 0.0f, g.soft_shadows ? std::tan(0.5f*env.sun.angular_diameter*kDegToRad) : 0,0,0);
        if (g.aa == AntiAliasing::Taa) {
            static constexpr float offsets[8][2] = {{0,-0.166667f},{-0.25f,0.166667f},{0.25f,-0.388889f},{-0.375f,-0.055556f},
                {0.125f,0.277778f},{-0.125f,-0.277778f},{0.375f,0.055556f},{-0.4375f,0.388889f}};
            cb.effects.z = offsets[phase_][0]*2/w_; cb.effects.w = offsets[phase_][1]*2/h_;
            projection.m[0][2]-=cb.effects.z; projection.m[1][2]-=cb.effects.w;
            phase_=(phase_+1)%8;
        }
        const Mat4 vp = projection*view;
        cb.previous_vp = history_valid_ ? last_vp_ : vp;
        last_vp_ = vp;
        if (linear()) {
            const Vec3 tint = g.white_balance == 6500 ? Vec3(1) : temperatureTint(static_cast<float>(g.white_balance));
            Settings data{Vec4(float(g.ao), g.ao_radius_cm*0.01f, g.contact_cm*0.01f, history_valid_ ? 1.0f : 0.0f),
                Vec4(tint,float(debug_))};
            ctx->UpdateSubresource(constants_.Get(),0,nullptr,&data,0,0);
            ctx->PSSetConstantBuffers(3,1,constants_.GetAddressOf());
        }
        return vp;
    }
    Mat4 previousModel(unsigned long long id, const Mat4& now, const Mesh& mesh, unsigned long long version) {
        if (graphics_.aa != AntiAliasing::Taa || id == 0) return now;
        current_[id] = {now, version, &mesh, mesh.revision};
        const auto old = previous_.find(id);
        if (old == previous_.end() || old->second.mesh_version != version || old->second.mesh != &mesh ||
            old->second.revision != mesh.revision) return now;
        return old->second.model;
    }
    void bind(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* color, ID3D11DepthStencilView* depth) {
        ID3D11RenderTargetView* views[4]={color};
        const float zero[4]={};
        for (int i=0;i<3;++i) {
            views[i+1]=auxiliary_[i].rtv.Get();
            if (views[i+1]) ctx->ClearRenderTargetView(views[i+1],zero);
        }
        ctx->OMSetRenderTargets(linear()?4:1,views,depth);
    }
    ID3D11ShaderResourceView* run(ID3D11DeviceContext* ctx, GpuOutputPass& output, GpuProfiler& profiler, ID3D11ShaderResourceView* input) {
        if (!linear()) return input;
        ID3D11ShaderResourceView* resources[4] = {};
        for (int i=0;i<3;++i) {
            auto& t=auxiliary_[i];
            if (t.resolved) ctx->ResolveSubresource(t.resolved.Get(),0,t.tex.Get(),0,DXGI_FORMAT_R16G16B16A16_FLOAT);
            resources[i]=t.srv.Get();
        }
        resources[3]=history_[index_].srv.Get();
        ctx->PSSetShaderResources(15,4,resources);
        int scratch=0;
        auto pass = [&](int id, Target& dst, RenderPass stage) {
            output.draw(ctx,input,dst.rtv.Get(),0,0,w_,h_,false,programs_[id].Get());
            input=dst.srv.Get(); profiler.draw(3); profiler.mark(ctx,stage);
        };
        if (graphics_.ao != Occlusion::Off && (debug_==0 || debug_==1)) pass(0,scratch_[scratch++],RenderPass::Ambient);
        if (graphics_.contact_shadows && (debug_==0 || debug_==2)) pass(1,scratch_[scratch++],RenderPass::Contact);
        if (graphics_.aa == AntiAliasing::Taa && (debug_==0 || debug_==5)) {
            index_ ^= 1;
            pass(2,history_[index_],RenderPass::Temporal);
            previous_.swap(current_); current_.clear(); history_valid_=true;
        }
        if (graphics_.bloom && !debug_) pass(3,scratch_[scratch%2],RenderPass::Bloom);
        pass(4,display_,RenderPass::Display);
        ID3D11ShaderResourceView* empty[4]={};
        ctx->PSSetShaderResources(15,4,empty);
        return display_.srv.Get();
    }
};

}  // namespace detail_rasterizergpu
}  // namespace core
}  // namespace cec

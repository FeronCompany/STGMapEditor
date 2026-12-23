#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include "render/Rasterizer.h"

namespace cec {
namespace core {
namespace detail_rasterizergpu {

class GpuProfiler {
public:
    void begin(ID3D11Device* device, ID3D11DeviceContext* context, bool enabled) {
        enabled_ = enabled;
        active_ = nullptr;
        current_ = {};
        completed_ = {};
        if (!enabled) {
            discard_before_ = sequence_ + 1;
            return;
        }
        current_.frame = ++sequence_;
        if (!device || !context || unsupported_) return;
        Slot& slot = slots_[sequence_ % kBufferedFrames];
        if (!slot.disjoint && !create(device, slot)) {
            unsupported_ = true;
            return;
        }
        // 只轮询数帧前的结果；GPU 尚未完成时跳过本次采集，不等待或强制提交。
        if (slot.pending && !poll(context, slot)) return;
        active_ = &slot;
        next_ = 0;
        context->Begin(slot.disjoint.Get());
        context->End(slot.stamps[0].Get());
    }

    void draw(unsigned int vertices, unsigned int instances = 1) {
        if (!enabled_) return;
        ++current_.draws;
        current_.triangles += static_cast<unsigned long long>(vertices / 3) * instances;
    }

    void mark(ID3D11DeviceContext* context, RenderPass pass) {
        if (!active_) return;
        const int index = static_cast<int>(pass);
        if (index < next_) return;
        active_->recorded[index] = true;
        while (next_ < index) active_->recorded[next_++] = false;
        context->End(active_->stamps[++next_].Get());
        if (pass == RenderPass::Resolve) context->End(active_->disjoint.Get());
    }

    void readback(unsigned long long bytes) { current_.readback_bytes = bytes; }
    void meshUpload(unsigned long long bytes) { if (enabled_) current_.mesh_upload_bytes += bytes; }

    RenderProfile finish(ID3D11DeviceContext* context, RenderProfile info) {
        info.frame = current_.frame;
        info.draws = current_.draws;
        info.triangles = current_.triangles;
        info.readback_bytes = current_.readback_bytes;
        info.mesh_upload_bytes = current_.mesh_upload_bytes;
        if (active_) {
            if (next_ == kPassCount) {
                active_->sample = info;
                active_->pending = true;
            } else {
                context->End(active_->disjoint.Get());
            }
            active_ = nullptr;
        }
        enabled_ = false;
        if (completed_.gpu_ms >= 0 && completed_.width == info.width && completed_.height == info.height &&
            completed_.mode == info.mode) return completed_;
        return info;
    }

private:
    static constexpr int kPassCount = static_cast<int>(RenderPass::Count);
    static constexpr int kBufferedFrames = 4;
    struct Slot {
        Microsoft::WRL::ComPtr<ID3D11Query> disjoint;
        Microsoft::WRL::ComPtr<ID3D11Query> stamps[kPassCount + 1];
        bool recorded[kPassCount] = {};
        bool pending = false;
        RenderProfile sample;
    };

    static bool create(ID3D11Device* device, Slot& slot) {
        D3D11_QUERY_DESC desc = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        if (FAILED(device->CreateQuery(&desc, slot.disjoint.GetAddressOf()))) return false;
        desc.Query = D3D11_QUERY_TIMESTAMP;
        for (auto& stamp : slot.stamps) {
            if (FAILED(device->CreateQuery(&desc, stamp.GetAddressOf()))) return false;
        }
        return true;
    }

    bool poll(ID3D11DeviceContext* context, Slot& slot) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT frequency = {};
        auto read = [&](ID3D11Query* query, void* data, UINT bytes) {
            return context->GetData(query, data, bytes, D3D11_ASYNC_GETDATA_DONOTFLUSH);
        };
        HRESULT hr = read(slot.disjoint.Get(), &frequency, sizeof(frequency));
        if (hr == S_FALSE) return false;
        slot.pending = false;
        if (FAILED(hr) || frequency.Disjoint || !frequency.Frequency || slot.sample.frame < discard_before_) return true;
        UINT64 ticks[kPassCount + 1] = {};
        for (int i = 0; i <= kPassCount; ++i) {
            if (i > 0 && !slot.recorded[i - 1]) {
                ticks[i] = ticks[i - 1];
                continue;
            }
            hr = read(slot.stamps[i].Get(), &ticks[i], sizeof(UINT64));
            if (hr == S_FALSE) {
                slot.pending = true;
                return false;
            }
            if (FAILED(hr) || (i && ticks[i] < ticks[i - 1])) return true;
        }
        const double ms = 1000.0 / static_cast<double>(frequency.Frequency);
        completed_ = slot.sample;
        completed_.gpu_ms = (ticks[kPassCount] - ticks[0]) * ms;
        for (int i = 0; i < kPassCount; ++i) completed_.pass_ms[i] = (ticks[i + 1] - ticks[i]) * ms;
        return true;
    }

    Slot slots_[kBufferedFrames];
    Slot* active_ = nullptr;
    int next_ = 0;
    bool enabled_ = false;
    bool unsupported_ = false;
    unsigned long long sequence_ = 0;
    unsigned long long discard_before_ = 0;
    RenderProfile current_;
    RenderProfile completed_;
};

}  // namespace detail_rasterizergpu
}  // namespace core
}  // namespace cec

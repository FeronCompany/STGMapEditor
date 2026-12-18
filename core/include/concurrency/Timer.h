#pragma once

#include <cstdint>
#include <functional>

#include "Export.h"

namespace cec {
namespace core {

using TimerId = std::uint64_t;

// 高性能统一计时器：最小堆调度 + 主线程到期队列 + 后台异步任务线程池。
// delay/repeat 回调在主线程调用 pump() 时执行，可安全操作脚本与场景；
// post 回调在后台工作线程异步执行，适合不直接触碰渲染/脚本状态的单次任务。
class CEC_CORE_API Timer {
public:
    static Timer& instance();

    // 延迟任务：延迟 delay_seconds 秒后在调用 pump() 的主线程执行一次。
    TimerId delay(double delay_seconds, std::function<void()> callback);
    // 定时任务：每隔 interval_seconds 秒在调用 pump() 的主线程重复执行。
    TimerId repeat(double interval_seconds, std::function<void()> callback);
    // 单次异步任务：尽快在后台工作线程执行一次；返回任务 ID 可用于取消。
    TimerId post(std::function<void()> callback);

    // 取消尚未执行的任务；周期任务取消后不再触发。任务不存在返回 false。
    bool cancel(TimerId id);
    // 在主线程调用：派发已到期的 delay/repeat 回调，返回本帧执行的回调数量。
    int pump();
    // 当前尚未执行/尚未取消的任务数量。
    int pendingCount() const;

    static double nowSeconds();

private:
    Timer();
    ~Timer();
    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;

    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace core
}  // namespace cec

#pragma once

#include <functional>

#include "cec/core/Export.h"

namespace cec {
namespace core {

// 极简持久线程池：只提供「并行 for」。
// 调用线程自己也参与干活，返回时保证所有任务都已完成（无异步语义，便于推理）。
class CEC_CORE_API TaskPool {
public:
    static TaskPool& instance();

    int threadCount() const;

    // 把 [0, count) 分发到多个线程，body(index) 之间必须互不依赖。
    void parallelFor(int count, const std::function<void(int)>& body);

private:
    TaskPool();
    ~TaskPool();
    TaskPool(const TaskPool&) = delete;
    TaskPool& operator=(const TaskPool&) = delete;

    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace core
}  // namespace cec

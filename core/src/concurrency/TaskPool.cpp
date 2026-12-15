#include "cec/core/concurrency/TaskPool.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "cec/core/diagnostics/Log.h"

namespace cec {
namespace core {

struct TaskPool::Impl {
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<std::thread> workers;
    const std::function<void(int)>* fn = nullptr;
    int count = 0;
    std::atomic<int> next{0};
    std::atomic<int> finished{0};
    unsigned long long generation = 0;
    bool stop = false;
    int worker_count = 0;
};

TaskPool& TaskPool::instance() {
    static TaskPool pool;
    return pool;
}

TaskPool::TaskPool() : impl_(new Impl()) {
    unsigned int hw = std::thread::hardware_concurrency();
    if (hw == 0) hw = 2;
    // 软光栅是纯计算负载，超线程收益有限：最多用 16 条工作线程。
    impl_->worker_count = static_cast<int>(std::min(16u, std::max(1u, hw - 1)));
    if (impl_->worker_count <= 1) {
        impl_->worker_count = 0;  // 单核机器直接串行
        LOG_FILE_INFO("task pool: single-threaded (hardware_concurrency={})", hw);
        return;
    }

    impl_->workers.reserve(static_cast<size_t>(impl_->worker_count));
    for (int i = 0; i < impl_->worker_count; ++i) {
        impl_->workers.emplace_back([this]() {
            unsigned long long seen = 0;
            for (;;) {
                {
                    std::unique_lock<std::mutex> lock(impl_->mutex);
                    impl_->cv.wait(lock, [&] { return impl_->stop || impl_->generation != seen; });
                    if (impl_->stop) return;
                    seen = impl_->generation;
                }
                if (impl_->fn) {
                    for (;;) {
                        int index = impl_->next.fetch_add(1, std::memory_order_relaxed);
                        if (index >= impl_->count) break;
                        (*impl_->fn)(index);
                    }
                }
                impl_->finished.fetch_add(1, std::memory_order_release);
            }
        });
    }
    LOG_FILE_INFO("task pool: {} worker threads (hardware_concurrency={})", impl_->worker_count, hw);
}

TaskPool::~TaskPool() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stop = true;
    }
    impl_->cv.notify_all();
    for (std::thread& worker : impl_->workers) {
        if (worker.joinable()) worker.join();
    }
    delete impl_;
    impl_ = nullptr;
}

int TaskPool::threadCount() const { return impl_->worker_count; }

void TaskPool::parallelFor(int count, const std::function<void(int)>& body) {
    if (count <= 0) return;
    const int workers = impl_->worker_count;
    if (workers <= 0 || count == 1) {
        for (int i = 0; i < count; ++i) body(i);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->fn = &body;
        impl_->count = count;
        impl_->next.store(0, std::memory_order_relaxed);
        impl_->finished.store(0, std::memory_order_relaxed);
        ++impl_->generation;
    }
    impl_->cv.notify_all();

    // 调用线程也参与，避免只剩 N 个 worker 而主线程空转。
    for (;;) {
        int index = impl_->next.fetch_add(1, std::memory_order_relaxed);
        if (index >= count) break;
        body(index);
    }

    while (impl_->finished.load(std::memory_order_acquire) < workers) {
        std::this_thread::yield();
    }

    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->fn = nullptr;
    }
}

}  // namespace core
}  // namespace cec

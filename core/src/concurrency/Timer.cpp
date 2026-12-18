#include "concurrency/Timer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "diagnostics/Log.h"

namespace cec {
namespace core {

namespace detail_timer {

int64_t nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

int64_t secondsToNs(double seconds) {
    if (!std::isfinite(seconds) || seconds <= 0.0) return 0;
    const double clamped = std::min(seconds, 1.0e9);
    return static_cast<int64_t>(clamped * 1.0e9);
}

}  // namespace detail_timer
using namespace detail_timer;

struct Timer::Impl {
    struct Task {
        TimerId id = 0;
        int64_t deadline_ns = 0;
        int64_t interval_ns = 0;
        bool repeat = false;
        bool async = false;
        std::atomic<bool> cancelled{false};
        std::function<void()> callback;
    };

    struct Later {
        bool operator()(const std::shared_ptr<Task>& a, const std::shared_ptr<Task>& b) const {
            return a->deadline_ns > b->deadline_ns;
        }
    };

    std::mutex mutex;
    std::condition_variable cv;
    std::priority_queue<std::shared_ptr<Task>, std::vector<std::shared_ptr<Task>>, Later> heap;
    std::unordered_map<TimerId, std::shared_ptr<Task>> active;
    std::vector<std::shared_ptr<Task>> ready;
    TimerId next_id = 1;
    uint64_t wake_generation = 0;
    bool stop = false;

    std::mutex async_mutex;
    std::condition_variable async_cv;
    std::deque<std::function<void()>> async_queue;
    std::atomic<bool> stop_flag{false};
    std::thread scheduler;
    std::vector<std::thread> workers;

    void start() {
        scheduler = std::thread([this]() { schedulerLoop(); });
        unsigned int hw = std::thread::hardware_concurrency();
        if (hw == 0) hw = 1;
        const unsigned int worker_count = std::min(4u, hw);
        workers.reserve(worker_count);
        for (unsigned int i = 0; i < worker_count; ++i) {
            workers.emplace_back([this]() { workerLoop(); });
        }
        LOG_FILE_INFO("timer: scheduler + {} async worker(s)", worker_count);
    }

    void shutdown() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stop = true;
            ++wake_generation;
        }
        cv.notify_all();
        {
            std::lock_guard<std::mutex> lock(async_mutex);
            stop_flag.store(true, std::memory_order_release);
        }
        async_cv.notify_all();
        if (scheduler.joinable()) scheduler.join();
        for (std::thread& worker : workers) {
            if (worker.joinable()) worker.join();
        }
    }

    TimerId schedule(bool repeat, double seconds, bool async, std::function<void()> callback) {
        if (!callback) return 0;
        if (repeat && (!std::isfinite(seconds) || seconds <= 0.0)) return 0;
        const int64_t delay_ns = secondsToNs(seconds);
        if (repeat && delay_ns <= 0) return 0;
        std::shared_ptr<Task> task = std::make_shared<Task>();
        task->deadline_ns = nowNs() + delay_ns;
        task->interval_ns = repeat ? delay_ns : 0;
        task->repeat = repeat;
        task->async = async;
        task->callback = std::move(callback);
        {
            std::lock_guard<std::mutex> lock(mutex);
            task->id = next_id++;
            active[task->id] = task;
            heap.push(task);
            ++wake_generation;
        }
        cv.notify_one();
        return task->id;
    }

    bool cancelTask(TimerId id) {
        if (id == 0) return false;
        {
            std::lock_guard<std::mutex> lock(mutex);
            auto found = active.find(id);
            if (found == active.end()) return false;
            found->second->cancelled.store(true, std::memory_order_release);
            active.erase(found);
            ++wake_generation;
        }
        cv.notify_one();
        return true;
    }

    void finishOneShot(const std::shared_ptr<Task>& task) {
        if (task->repeat) return;
        std::lock_guard<std::mutex> lock(mutex);
        auto found = active.find(task->id);
        if (found != active.end() && found->second == task) active.erase(found);
    }

    void schedulerLoop() {
        for (;;) {
            std::vector<std::shared_ptr<Task>> due;
            {
                std::unique_lock<std::mutex> lock(mutex);
                for (;;) {
                    if (stop) return;
                    const int64_t now = nowNs();
                    while (!heap.empty() && heap.top()->cancelled.load(std::memory_order_acquire)) heap.pop();
                    if (heap.empty()) {
                        cv.wait(lock, [this]() { return stop || !heap.empty(); });
                        continue;
                    }
                    const int64_t next = heap.top()->deadline_ns;
                    if (next > now) {
                        const uint64_t generation = wake_generation;
                        cv.wait_until(lock, std::chrono::steady_clock::time_point(std::chrono::nanoseconds(next)),
                                      [this, generation, next]() {
                                          if (stop || wake_generation != generation) return true;
                                          return !heap.empty() && heap.top()->deadline_ns < next;
                                      });
                        continue;
                    }
                    while (!heap.empty()) {
                        std::shared_ptr<Task> task = heap.top();
                        if (task->cancelled.load(std::memory_order_acquire)) {
                            heap.pop();
                            continue;
                        }
                        if (task->deadline_ns > now) break;
                        heap.pop();
                        if (task->repeat) {
                            int64_t next_deadline = task->deadline_ns + task->interval_ns;
                            if (next_deadline <= now) next_deadline = now + task->interval_ns;
                            task->deadline_ns = next_deadline;
                            heap.push(task);
                        }
                        due.push_back(task);
                    }
                    break;
                }
            }
            if (due.empty()) continue;
            std::vector<std::function<void()>> async_callbacks;
            {
                std::lock_guard<std::mutex> lock(mutex);
                for (const std::shared_ptr<Task>& task : due) {
                    if (task->cancelled.load(std::memory_order_acquire)) continue;
                    if (task->async) {
                        async_callbacks.push_back([this, task]() {
                            if (task->cancelled.load(std::memory_order_acquire)) return;
                            try {
                                task->callback();
                            } catch (const std::exception& error) {
                                LOG_FILE_ERROR("async task error: {}", error.what());
                            } catch (...) {
                                LOG_FILE_ERROR("async task error: unknown exception");
                            }
                            finishOneShot(task);
                        });
                    } else {
                        ready.push_back(task);
                    }
                }
            }
            if (!async_callbacks.empty()) {
                {
                    std::lock_guard<std::mutex> lock(async_mutex);
                    for (std::function<void()>& callback : async_callbacks) async_queue.push_back(std::move(callback));
                }
                async_cv.notify_all();
            }
        }
    }

    void workerLoop() {
        for (;;) {
            std::function<void()> callback;
            {
                std::unique_lock<std::mutex> lock(async_mutex);
                async_cv.wait(lock, [this]() {
                    return stop_flag.load(std::memory_order_acquire) || !async_queue.empty();
                });
                if (stop_flag.load(std::memory_order_acquire)) return;
                callback = std::move(async_queue.front());
                async_queue.pop_front();
            }
            try {
                callback();
            } catch (const std::exception& error) {
                LOG_FILE_ERROR("async worker error: {}", error.what());
            } catch (...) {
                LOG_FILE_ERROR("async worker error: unknown exception");
            }
        }
    }
};

Timer& Timer::instance() {
    static Timer timer;
    return timer;
}

Timer::Timer() : impl_(new Impl()) { impl_->start(); }

Timer::~Timer() {
    if (impl_) {
        impl_->shutdown();
        delete impl_;
        impl_ = nullptr;
    }
}

TimerId Timer::delay(double delay_seconds, std::function<void()> callback) {
    return impl_->schedule(false, delay_seconds, false, std::move(callback));
}

TimerId Timer::repeat(double interval_seconds, std::function<void()> callback) {
    return impl_->schedule(true, interval_seconds, false, std::move(callback));
}

TimerId Timer::post(std::function<void()> callback) {
    return impl_->schedule(false, 0.0, true, std::move(callback));
}

bool Timer::cancel(TimerId id) { return impl_->cancelTask(id); }

int Timer::pump() {
    std::vector<std::shared_ptr<Impl::Task>> batch;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        batch.swap(impl_->ready);
    }
    int executed = 0;
    for (const std::shared_ptr<Impl::Task>& task : batch) {
        if (task->cancelled.load(std::memory_order_acquire)) continue;
        try {
            task->callback();
            ++executed;
        } catch (const std::exception& error) {
            LOG_FILE_ERROR("timer callback error: {}", error.what());
        } catch (...) {
            LOG_FILE_ERROR("timer callback error: unknown exception");
        }
        impl_->finishOneShot(task);
    }
    return executed;
}

int Timer::pendingCount() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return static_cast<int>(impl_->active.size());
}

double Timer::nowSeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace core
}  // namespace cec

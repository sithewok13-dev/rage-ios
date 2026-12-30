// Something that is worked on beside the game, on a thread of its own: `go` begins a piece of work and returns at once, and
// whoever looks at the thing afterwards waits until that is done. What comes out is the same as if it had been done on the
// spot, as long as the work reads nothing that the game changes meanwhile.
#pragma once
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

#ifdef __APPLE__
#include <pthread/qos.h>
#endif

#include "engine/render/run_log.h"

namespace rage::game {

template <class T>
class Aside {
public:
    Aside() = default;
    Aside(const Aside&) = delete;
    Aside& operator=(const Aside&) = delete;
    ~Aside() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            work_ = nullptr, stop_ = true;  // what has not begun is of no use any more
        }
        wake_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

    T* operator->() { return finish(), &thing_; }
    const T* operator->() const { return finish(), &thing_; }
    void reset() { finish(), thing_ = T(); }
    // Without a thread until the next go(): for whoever copies the process, since a copy has only the thread that made it.
    void rest() {
        finish();
        if (!thread_.joinable()) return;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        wake_.notify_all();
        thread_.join();
        stop_ = false;
    }

    void go(std::function<void(T&)> work) {
        finish();
        if (!thread_.joinable() && !alone_) try {
                thread_ = std::thread([this] { run(); });
            } catch (const std::system_error&) {
                alone_ = true;  // the system has no more of them
            }
        if (alone_) return work(thing_);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            work_ = std::move(work);
        }
        wake_.notify_one();
    }

private:
    // Does the work here if the thread has not come to it: so nobody ever waits for a thread that does not get its turn.
    void finish() const {
        std::unique_lock<std::mutex> lock(mutex_);
        if (const std::function<void(T&)> mine = std::exchange(work_, nullptr)) {
            lock.unlock();
            return mine(thing_);
        }
        done_.wait(lock, [&] { return !busy_; });
        if (failure_) std::rethrow_exception(std::exchange(failure_, nullptr));
    }

    void run() {
#ifdef __APPLE__
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, 0);
#endif
        runlog::guardThread();
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            wake_.wait(lock, [&] { return stop_ || work_; });
            if (stop_) return;
            const std::function<void(T&)> mine = std::exchange(work_, nullptr);
            busy_ = true;
            lock.unlock();
            std::exception_ptr failure;
            try {
                mine(thing_);
            } catch (...) {
                failure = std::current_exception();
            }
            lock.lock();
            busy_ = false, failure_ = failure;
            done_.notify_all();
        }
    }

    mutable T thing_{};
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    mutable std::condition_variable done_;
    mutable std::function<void(T&)> work_;  // that has not begun
    mutable std::exception_ptr failure_;
    bool busy_ = false, stop_ = false, alone_ = false;
    std::thread thread_;
};

}  // namespace rage::game

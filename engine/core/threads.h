// Work that several threads do at once, ended in good order whatever goes wrong in one of them.
#pragma once

#include <exception>
#include <mutex>
#include <new>
#include <system_error>
#include <thread>
#include <vector>

namespace rage {

// Calls `work` on so many threads, this one among them, and returns when all are done. What the first of them throws is thrown
// here then: in a thread of its own it would be the end of the program. When the system gives no more threads, fewer do it, so
// each call has to go on until nothing is left to do.
template <class Work>
void together(size_t threads, const Work& work) {
    std::mutex lock;
    std::exception_ptr failure;
    const auto guarded = [&] {
        try {
            work();
        } catch (...) {
            std::lock_guard<std::mutex> l(lock);
            if (!failure) failure = std::current_exception();
        }
    };
    std::vector<std::thread> pool;
    try {
        pool.reserve(threads);
        for (size_t k = 1; k < threads; ++k) pool.emplace_back(guarded);
    } catch (const std::system_error&) {
    } catch (const std::bad_alloc&) {
    }
    guarded();
    for (std::thread& t : pool) t.join();
    if (failure) std::rethrow_exception(failure);
}

}  // namespace rage

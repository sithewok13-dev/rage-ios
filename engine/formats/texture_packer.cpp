#include "engine/formats/texture_packer.h"

#include <algorithm>
#include <chrono>

#include "engine/formats/page_atlas.h"

namespace rage {
namespace {

double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

}  // namespace

TexturePacker::TexturePacker(size_t mostBytes) : most_(mostBytes) {}

TexturePacker::~TexturePacker() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        waiting_.clear();
    }
    stop();
}

void TexturePacker::add(uint32_t place, Texture unpacked, Pack pack) {
    // Only levels that need it pay for the threads. The one that adds is busy too.
    if (threads_.empty())
        for (unsigned i = std::max(1u, std::min(kMaxWorkers, std::thread::hardware_concurrency()) - 1); i-- > 0;) threads_.emplace_back([this] { work(); });
    const size_t bytes = unpacked.data.size();
    const double from = seconds();
    std::unique_lock<std::mutex> lock(mutex_);
    room_.wait(lock, [&] { return failure_ || !bytes_ || bytes_ + bytes <= most_; });
    waited_ += seconds() - from;
    if (failure_) return;  // finish() says so
    bytes_ += bytes;
    waiting_.push_back({place, bytes, std::move(unpacked), std::move(pack)});
    more_.notify_one();
}

void TexturePacker::finish(std::vector<Texture>& textures) {
    const double from = seconds();
    stop();
    waited_ += seconds() - from;
    if (failure_) std::rethrow_exception(failure_);
    for (auto& [place, t] : done_) {
        if (place >= textures.size()) continue;
        t.name = std::move(textures[place].name);
        textures[place] = std::move(t);
        ++packed_;
    }
    done_.clear();
}

void TexturePacker::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        over_ = true;
    }
    more_.notify_all();
    for (std::thread& t : threads_) t.join();
    threads_.clear();
    over_ = false;
}

void TexturePacker::work() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        more_.wait(lock, [&] { return over_ || !waiting_.empty(); });
        if (waiting_.empty()) return;
        Job job = std::move(waiting_.front());
        waiting_.pop_front();
        lock.unlock();
        Texture packed;
        std::exception_ptr failure;
        try {
            packed = job.pack(std::move(job.texture));
        } catch (...) {
            failure = std::current_exception();
        }
        job.texture = Texture(), job.pack = nullptr;
        lock.lock();
        bytes_ -= job.bytes;
        if (failure) {
            if (!failure_) failure_ = failure;
            for (const Job& j : waiting_) bytes_ -= j.bytes;
            waiting_.clear();
        } else if (!failure_) {
            done_.emplace_back(job.place, std::move(packed));
        }
        room_.notify_all();
    }
}

}  // namespace rage

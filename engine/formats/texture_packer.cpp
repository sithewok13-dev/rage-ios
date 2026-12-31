#include "engine/formats/texture_packer.h"

#include <algorithm>
#include <chrono>

#include "engine/formats/page_atlas.h"

namespace rage {
namespace {

double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

}  // namespace

TexturePacker::TexturePacker(size_t mostBytes, size_t mostWaiting) : most_(mostBytes), mostWaiting_(mostWaiting) {}

TexturePacker::~TexturePacker() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        waiting_.clear();
    }
    stop();
}

void TexturePacker::add(uint32_t place, size_t holds, size_t needs, Pack pack) {
    // Only levels that need it pay for the threads. The one that adds is busy too.
    if (threads_.empty())
        for (unsigned i = std::max(1u, std::min(kMaxWorkers, std::thread::hardware_concurrency()) - 1); i-- > 0;) threads_.emplace_back([this] { work(); });
    std::unique_lock<std::mutex> lock(mutex_);
    while (!failure_ && held_ && held_ + holds > mostWaiting_) help(lock);
    if (failure_) return;  // finish() says so
    held_ += holds;
    waiting_.push_back({place, holds, needs, std::move(pack)});
    more_.notify_one();
}

void TexturePacker::add(uint32_t place, Texture unpacked, std::function<Texture(Texture)> pack) {
    const size_t bytes = unpacked.data.size();
    add(place, bytes, bytes, [from = std::make_shared<Texture>(std::move(unpacked)), pack = std::move(pack)] { return pack(std::move(*from)); });
}

void TexturePacker::help(std::unique_lock<std::mutex>& lock) {
    if (ready()) return packOne(lock);
    const double from = seconds();
    room_.wait(lock);
    waited_ += seconds() - from;
}

void TexturePacker::settle() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (busy_ || !waiting_.empty()) help(lock);
}

void TexturePacker::finish(std::vector<Texture>& textures) {
    settle();
    stop();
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
        more_.wait(lock, [&] { return waiting_.empty() ? over_ : ready(); });
        if (waiting_.empty()) return;
        packOne(lock);
    }
}

std::vector<TexturePacker::Job>::iterator TexturePacker::best() {
    auto best = waiting_.end();
    for (auto j = waiting_.begin(); j != waiting_.end(); ++j)
        if ((!packing_ || packing_ + j->needs <= most_) && (best == waiting_.end() || j->needs > best->needs)) best = j;
    return best;
}

void TexturePacker::packOne(std::unique_lock<std::mutex>& lock) {
    const auto at = best();
    Job job = std::move(*at);
    waiting_.erase(at);
    held_ -= job.holds, packing_ += job.needs, ++busy_;
    lock.unlock();
    room_.notify_all();
    Texture packed;
    std::exception_ptr failure;
    try {
        packed = job.pack();
    } catch (...) {
        failure = std::current_exception();
    }
    job.pack = nullptr;
    lock.lock();
    packing_ -= job.needs, --busy_;
    if (!failure && !failure_) {
        try {
            done_.emplace_back(job.place, std::move(packed));
        } catch (...) {
            failure = std::current_exception();
        }
    }
    if (failure) {
        if (!failure_) failure_ = failure;
        waiting_.clear(), held_ = 0;
    }
    room_.notify_all(), more_.notify_all();
}

}  // namespace rage

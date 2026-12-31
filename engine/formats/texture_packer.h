// Packs textures for the GPU beside whatever else a level's loading does.
//
//   TexturePacker packer;
//   packer.add(index, std::move(unpacked), [](Texture t) { return compressTexture(t, true, formats); });  // any number
//   packer.finish(scene.textures);  // waits, and puts each in its place; the name stays that of the place. More may follow
//
// Unpacked they are large, so add() waits, or does some of it, while too much of that is about. Destroyed before finish(), it drops what has
// not been begun and waits only for what has. What goes wrong in a thread is thrown by finish().
#pragma once
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "engine/scene/scene.h"

namespace rage {

class TexturePacker {
public:
    using Pack = std::function<Texture()>;
    static constexpr size_t kMostBytes = 16 << 20;    // that those being packed need. A larger one goes alone
    static constexpr size_t kMostWaiting = 24 << 20;  // that the others hold

    explicit TexturePacker(size_t mostBytes = kMostBytes, size_t mostWaiting = kMostWaiting);
    ~TexturePacker();
    TexturePacker(const TexturePacker&) = delete;
    TexturePacker& operator=(const TexturePacker&) = delete;

    // `holds`: about how many bytes `pack` keeps until it runs, `needs`: how many then. Whoever adds helps when there is no
    // room, and so do settle() and finish().
    void add(uint32_t place, size_t holds, size_t needs, Pack pack);
    void add(uint32_t place, Texture unpacked, std::function<Texture(Texture)> pack);
    void settle();  // until nothing is left to do, for whoever wants all the threads
    void finish(std::vector<Texture>& textures);

    size_t packed() const { return packed_; }          // after finish()
    double secondsWaited() const { return waited_; }   // by whoever calls add() and finish()

private:
    struct Job {
        uint32_t place = 0;
        size_t holds = 0, needs = 0;
        Pack pack;
    };
    void work();
    // The largest that there is memory for, or the end. What takes long must not come last, when the others have nothing to do.
    std::vector<Job>::iterator best();
    bool ready() { return best() != waiting_.end(); }
    void help(std::unique_lock<std::mutex>& lock);  // by packing one, or by waiting for what others do
    void packOne(std::unique_lock<std::mutex>& lock);  // once ready()
    void stop();

    const size_t most_, mostWaiting_;
    std::mutex mutex_;
    std::condition_variable more_, room_;
    std::vector<Job> waiting_;
    std::vector<std::pair<uint32_t, Texture>> done_;
    std::vector<std::thread> threads_;
    std::exception_ptr failure_;
    size_t held_ = 0, packing_ = 0, packed_ = 0;
    unsigned busy_ = 0;
    double waited_ = 0;
    bool over_ = false;
};

}  // namespace rage
